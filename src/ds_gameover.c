/* The prototype's own Game Over and victory screens, brought back (an addition).
 *
 * The prototype still holds the front end of the game it was made from: its
 * code, its level (frontend_lvl/01) and its music (mus_game_over). That front
 * end has a "game over" state, 0x2B, which it opened by itself when a mission
 * was lost with no craft left. No mission of the prototype ever led there.
 * A lost mission does now: the front end is started in a process of its own,
 * as the bridge is, its first change of state is sent to 0x2B, and leaving
 * the screen starts the mission again.
 *
 * It has a "mission successful" state too, 0x28: the title and its music, then
 * the page of figures, 0x2A, with the medal and what the next one takes. A won
 * mission leads there, and the page is filled with the figures of our mission
 * (DS_RESULT, written by ds_campaign.c). Leaving it starts the next mission. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include "recomp/gen/recomp_types.h"
#include "ds_game.h"
#include <mmsystem.h>
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#define GAME_OVER 0x2B
#define VICTORY   0x28
#define FIGURES   0x2A

extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
extern int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t);

extern int ds_campaign_goal(int i, int medal, float *t, int *kills, int *lost);
extern void sub_0001AA00(void);         /* gsys malloc: ecx name, edx line, (size, flags) */
extern void sub_0006EDD0(void);         /* ecx = a text of the page, (characters) */

int ds_gameover_on;                     /* this process is the Game Over screen, or with 2 the victory screen */

/* The music of the two screens. The program asks for it (mus_game_over,
 * mus_mission_complete) but never starts what streams music from the disc
 * (0x37E740 has no caller), so that none of it is ever heard. It is all in the
 * game's files: a song names samples, a sample is Vorbis packets in a .vsmp
 * file (blocks "MARF", each packet after a 16-bit length times 16), and its two
 * header packets are in the sound group, in memory. Put in Ogg pages, they are
 * decoded by stb_vorbis and played here. */
extern void sub_0036AA50(void);         /* cx = a sample: [0] file name, [4] its entry (ids, place, size) */
extern int ds_game_music_on;
#define SAMPLES(i) (0x9FB568 + 32 * (i))        /* the groups loaded: +8 their samples, +0x10 their entries */
static unsigned char *ogg; static unsigned ogg_n, ogg_seq;
static void ogg_page(const unsigned char *p, unsigned n, int flags, uint32_t pos)
{
    static uint32_t T[256]; unsigned i, k, segs = n / 255 + 1; unsigned char *o = ogg + ogg_n; uint32_t c = 0;
    if (!T[1]) for (i = 0; i < 256; i++) { uint32_t r = i << 24; for (k = 0; k < 8; k++) r = r & 0x80000000u ? r << 1 ^ 0x04C11DB7 : r << 1; T[i] = r; }
    memset(o, 0, 27); memcpy(o, "OggS", 4); o[5] = (unsigned char)flags; memcpy(o + 6, &pos, 4); o[14] = 1; memcpy(o + 18, &ogg_seq, 4); ogg_seq++;
    o[26] = (unsigned char)segs; memset(o + 27, 255, segs - 1); o[27 + segs - 1] = (unsigned char)(n % 255);
    memcpy(o + 27 + segs, p, n); n += 27 + segs;
    for (i = 0; i < n; i++) c = c << 8 ^ T[c >> 24 ^ o[i]];
    memcpy(o + 22, &c, 4); ogg_n += n;
}
/* A stereo sample (either of its two ids) decoded: frames, 0 = no. */
static int sample(unsigned id, short **pcm, int *rate)
{
    static const unsigned char no_comment[16] = { 3, 'v', 'o', 'r', 'b', 'i', 's', 0, 0, 0, 0, 0, 0, 0, 0, 1 };
    uint32_t r = ds_call(sub_0036AA50, id, 0, 0, 0), ent, t = 0, x = 0, at, size, q, sz, end; const char *n; char path[MAX_PATH]; FILE *f; unsigned char *d; int i, k, ch = 0, got; unsigned np = 0;
    if (!r) return 0;
    n = (const char *)XBOX_PTR(MEM32(r)); ent = MEM32(r + 4); at = MEM32(ent + 4); size = MEM32(ent + 8);
    for (i = 0; i < 64 && !x; i++) {                    /* its header packets */
        uint32_t e = MEM32(SAMPLES(i) + 0x10);
        if (e < 0x10000 || e > ent || ent - e > 12 * 256) continue;
        t = MEM32(SAMPLES(i) + 8);
        for (k = 0; k < 256 && MEM16(t + 32 * k) != 0xFFFF; k++)
            if ((MEM16(t + 32 * k) == MEM16(ent) || MEM16(t + 32 * k) == MEM16(ent + 2)) && MEM32(t + 32 * k + 0x1C)) { x = t + MEM32(t + 32 * k + 0x1C); break; }
    }
    if (!x || MEM32(x + 4) != 0x56494431 || MEM32(x + 0x24) != 0x48454144 || size > 0x1000000) return 0;
    x += 0x24 + 0x3C;
    if (!strrchr(n, '\\')) return 0;
    snprintf(path, sizeof path, "game\\data%s", strrchr(n, '\\'));
    f = fopen(path, "rb"); d = malloc(size); ogg = malloc(size * 2 + 0x10000); ogg_n = ogg_seq = 0;
    if (!f || !d || !ogg || fseek(f, (long)at, SEEK_SET) || fread(d, 1, size, f) != size) { if (f) fclose(f); free(d); free(ogg); fprintf(stderr, "[SONG] %s: not read\n", path); return 0; }
    fclose(f);
    ogg_page((unsigned char *)XBOX_PTR(x + 2), MEM16(x) >> 4, 2, 0); x += 2 + (MEM16(x) >> 4);
    ogg_page(no_comment, 16, 0, 0);
    ogg_page((unsigned char *)XBOX_PTR(x + 2), MEM16(x) >> 4, 0, 0);
    for (q = 0; q + 0x34 < size && !memcmp(d + q, "MARF", 4); q += sz) {
        memcpy(&sz, d + q + 4, 4); memcpy(&end, d + q + 0x2C, 4); end += q + 0x34 - 6;
        if (sz < 0x34 || q + sz > size) break;
        if (end > q + sz) end = q + sz;
        for (k = (int)q + 0x34; k + 2 < (int)(q + sz); ) {
            unsigned len = (d[k] | d[k + 1] << 8) >> 4;
            if (!len || k + 2 + len > q + sz) break;
            ogg_page(d + k + 2, len, 0, ++np * 1024); k += 2 + (int)len;
        }
    }
    got = stb_vorbis_decode_memory(ogg, (int)ogg_n, &ch, rate, pcm);
    free(d); free(ogg);
    fprintf(stderr, "[SONG] %s: %u packets, %d frames, %d channels, %d Hz\n", path, np, got, ch, *rate); fflush(stderr);
    return got > 0 && ch == 2 ? got : 0;
}
static struct { short *pcm; int n; } song[2]; static int song_rate; static volatile LONG song_end;
static DWORD WINAPI song_run(LPVOID u)          /* the first part once, the second for ever */
{
    enum { NB = 4, FR = 1600 };
    static short buf[NB][FR * 2]; WAVEHDR hd[NB]; WAVEFORMATEX wf; HWAVEOUT wo = NULL; int i, k, part = song[0].n ? 0 : 1, pos = 0; float full = 0.42f, vol = full;
    (void)u;
    if (getenv("DS_MUSIC_VOLUME")) full = vol = (float)atof(getenv("DS_MUSIC_VOLUME")) * 0.68f;
    memset(&wf, 0, sizeof wf); wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = (DWORD)song_rate; wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = (DWORD)song_rate * 4;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL)) { fprintf(stderr, "[SONG] no sound device\n"); return 0; }
    memset(hd, 0, sizeof hd);
    for (i = 0; i < NB; i++) { hd[i].lpData = (LPSTR)buf[i]; hd[i].dwBufferLength = sizeof buf[i]; waveOutPrepareHeader(wo, &hd[i], sizeof hd[i]); hd[i].dwFlags |= WHDR_DONE; }
    for (i = 0; ; i = (i + 1) % NB) {
        while (!(hd[i].dwFlags & WHDR_DONE)) Sleep(5);
        for (k = 0; k < FR; k++) {
            if (pos >= song[part].n) { part = 1; pos = 0; }
            if (song_end && vol > 0) vol -= full / (0.4f * song_rate);
            if (vol < 0) vol = 0;
            buf[i][k * 2] = (short)(song[part].pcm[pos * 2] * vol); buf[i][k * 2 + 1] = (short)(song[part].pcm[pos * 2 + 1] * vol); pos++;
        }
        waveOutWrite(wo, &hd[i], sizeof hd[i]);
    }
}
static void song_start(unsigned first, unsigned loop)
{
    static int done; int r = 0;
    if (done || !ds_game_music_on || getenv("RECOMP_MUTE")) return;
    done = 1;
    if (first) song[0].n = sample(first, &song[0].pcm, &r);
    song[1].n = sample(loop, &song[1].pcm, &song_rate);
    if (!song[1].n || (song[0].n && r != song_rate)) return;
    CloseHandle(CreateThread(NULL, 0, song_run, NULL, 0, NULL));
}
static struct { int kills, shots, hits, lost, prestige, medal; float t; } R;

/* From a lost mission (0 to 7, set in DS_MISSION for the way back). */
void ds_gameover_open(int mission)
{
    char b[16]; sprintf(b, "%d", mission);
    SetEnvironmentVariableA("DS_MISSION", b); SetEnvironmentVariableA("DS_GAMEOVER", "1");
    fprintf(stderr, "[GAMEOVER] opening\n"); fflush(stderr);
    xbox_FramebufferWindowRestart("frontend:1", "");
}
/* From a won one. */
void ds_victory_open(int mission, float t, int kills, int shots, int hits, int lost, int prestige, int medal)
{
    char b[128]; sprintf(b, "%d", mission);
    SetEnvironmentVariableA("DS_MISSION", b); SetEnvironmentVariableA("DS_GAMEOVER", "2");
    sprintf(b, "%.2f %d %d %d %d %d %d", t, kills, shots, hits, lost, prestige, medal);
    SetEnvironmentVariableA("DS_RESULT", b);
    fprintf(stderr, "[VICTORY] opening: %s\n", b); fflush(stderr);
    xbox_FramebufferWindowRestart("frontend:1", "");
}
/* Before the game reads anything. */
void ds_gameover_boot(void)
{
    const char *e = getenv("DS_GAMEOVER"); FILE *f;
    if (!e || atoi(e) < 1) return;
    ds_gameover_on = atoi(e);
    e = getenv("DS_RESULT");
    if (ds_gameover_on == 2 && (!e || sscanf(e, "%f %d %d %d %d %d %d", &R.t, &R.kills, &R.shots, &R.hits, &R.lost, &R.prestige, &R.medal) != 7)) memset(&R, 0, sizeof R);
    f = fopen("game\\startlvl.txt", "w");
    if (f) { fprintf(f, "frontend:1\n"); fclose(f); }
    _putenv("DS_CAMPAIGN=0"); _putenv("DS_HIDE_DEBUG_TEXT=1");
}

static void leave(void)                 /* the mission starts over, or the next one starts */
{
    static int gone; const char *e = getenv("DS_MISSION"), *name = "", *b, *c; int m = e ? atoi(e) : 0, medal; float t; char num[16];
    if (gone) return;
    gone = 1;
    SetEnvironmentVariableA("DS_GAMEOVER", "0"); SetEnvironmentVariableA("DS_CAMPAIGN", "1");
    SetEnvironmentVariableA("DS_HIDE_DEBUG_TEXT", NULL); SetEnvironmentVariableA("DS_RESULT", NULL);
    fprintf(stderr, "[%s] closing\n", ds_gameover_on == 2 ? "VICTORY" : "GAMEOVER"); fflush(stderr);
    if (ds_gameover_on == 2 && !ds_campaign_info(++m, &name, &b, &c, &medal, &t)) {      /* that was the last one */
        if (getenv("DS_MENU")) { SetEnvironmentVariableA("DS_MENU", "2"); xbox_FramebufferWindowRestart("", "Main menu"); return; }
        m = 0;
    }
    ds_campaign_info(m, &name, &b, &c, &medal, &t);
    sprintf(num, "%d", m); SetEnvironmentVariableA("DS_MISSION", num);
    xbox_FramebufferWindowRestart("", name);
}
static void victory_song(void)          /* each frame, until the sounds are there */
{
    if (ds_call(sub_0036AA50, 0x66, 0, 0, 0)) { ds_frame_hook = NULL; song_start(0x68, 0x66); }
}
/* ecx = the front end, (state, how): change of state. */
extern void sub_003A5F80_orig(void);
void sub_003A5F80(void)
{
    static int n;
    if (ds_gameover_on && !(ds_gameover_on == 2 && n == 1 && MEM32(g_esp + 4) == FIGURES)) {
        if (n++) { if (ds_gameover_on == 2) leave(); g_esp += 12; return; }
        MEM32(g_esp + 4) = ds_gameover_on == 2 ? VICTORY : GAME_OVER;
        if (ds_gameover_on == 2) ds_frame_hook = victory_song;
    }
    sub_003A5F80_orig();
}
/* A text of the page, made as the game makes its title. */
extern void sub_0006DD00(void), sub_0006DCD0(void), sub_0006DE10(void), sub_0006DF90(void), sub_0006DE00(void), sub_0006DF40(void);
static uint32_t bits(float f) { uint32_t u; memcpy(&u, &f, 4); return u; }
static void text(uint32_t t, uint32_t chars, float x, float y, float scale)
{
    uint32_t a[2];
    ds_call(sub_0006EDD0, t, 0, 1, &chars);
    a[0] = bits(x); a[1] = bits(y); ds_call(sub_0006DD00, t, 0, 2, a);
    a[0] = 0; a[1] = bits(1 / 12.0f); ds_call(sub_0006DCD0, t, 0, 2, a);
    a[0] = 2; ds_call(sub_0006DE10, t, 0, 1, a);
    a[0] = bits(scale); ds_call(sub_0006DF90, t, 0, 1, a);
    a[0] = 1; ds_call(sub_0006DE00, t, 0, 1, a);
}
/* The Game Over screen waits for a choice: up or down, then A (or START). */
static volatile LONG pick, picked; static int ready;
static uint32_t entry[2];
static void tint(uint32_t t, int r, int g, int b)
{
    uint32_t a[5]; a[0] = 0; a[1] = (uint32_t)r; a[2] = (uint32_t)g; a[3] = (uint32_t)b; a[4] = 255;
    ds_call(sub_0006DF40, t, 0, 5, a);
}
int ds_gameover_pad(uint8_t *r)         /* the pad's report, on its way to the game, which gets none of it */
{
    static int up0, down0, go0 = 1; short y; int up, down, go;
    if (ds_gameover_on != 1) return 0;
    memcpy(&y, r + 14, 2);
    up = (r[2] & 1) || y > 16000; down = (r[2] & 2) || y < -16000; go = r[4] > 60 || (r[2] & 0x10);
    if (ready && !picked) {
        if (up && !up0) pick = 0;
        if (down && !down0) pick = 1;
        if (go && !go0) picked = 1;
    }
    up0 = up; down0 = down; go0 = go;
    memset(r + 2, 0, 18);
    return 1;
}
static void choice(void)                /* each frame */
{
    static int shown = -1, wait; int i, p = pick;
    if (!ready) return;
    if (p != shown) {
        for (i = 0; i < 2; i++) if (i == p) tint(entry[i], 235, 215, 125); else tint(entry[i], 120, 124, 134);
        shown = p;
    }
    if (!picked) return;
    song_end = 1;
    if (wait++ < 24) return;            /* the music goes down */
    ready = 0;
    if (!p) { leave(); return; }
    SetEnvironmentVariableA("DS_GAMEOVER", "0"); SetEnvironmentVariableA("DS_CAMPAIGN", "1");
    SetEnvironmentVariableA("DS_HIDE_DEBUG_TEXT", NULL); SetEnvironmentVariableA("DS_MENU", "2");
    fprintf(stderr, "[GAMEOVER] mission aborted: back to the bridge\n"); fflush(stderr);
    xbox_FramebufferWindowRestart("", "Main menu");
}
/* State 0x2B: the title and the music, for the seconds at +8 of its data. */
#define TITLE_TIME 6.0f
extern void sub_003B3F80_orig(void);
void sub_003B3F80(void)
{
    uint32_t me = g_ecx, d, n, a[2], s; int i, k; static const char *const w[2] = { "Retry mission", "Abort mission" };
    sub_003B3F80_orig();
    if (!ds_gameover_on) return;
    d = MEM32(me + 0x10); MEMF(d + 8) = ds_gameover_on == 1 ? 1e9f : TITLE_TIME;
    if (ds_gameover_on != 1) return;
    song_start(0, 0x136);
    if (ready) return;
    a[0] = 64; a[1] = 0; s = ds_call(sub_0001AA00, 0x512768, 0xFFFFFFFFu, 2, a);
    if (!s) { MEMF(d + 8) = TITLE_TIME; return; }
    for (i = 0; i < 2; i++) {
        for (k = 0; k == 0 || w[i][k - 1]; k++) MEM8(s + 32 * i + k) = (uint8_t)w[i][k];
        n = MEM8(d + 0x55); MEM8(d + 0x55) = (uint8_t)(n + 1);
        entry[i] = MEM32(MEM32(me + 4) + 0x48) + 0x6C * n;
        text(entry[i], s + 32 * i, 0.5f, 0.67f + 0.08f * i, 0.45f);
    }
    ds_frame_hook = choice; ready = 1; choice();
}

/* Line i of the texts of the page: characters 1, 2 and 3 are its colours
 * (white, green for what is good enough for the next medal, red for what is not). */
static void put(uint32_t me, int i, const char *s)
{
    static uint32_t buf; uint32_t a; int k;
    if (!buf) { uint32_t args[2] = { 1024, 0 }; buf = ds_call(sub_0001AA00, 0x512768, 0xFFFFFFFFu, 2, args); }
    if (!buf) return;
    for (k = 0; s[k] && k < 500; k++) MEM8(buf + k) = (uint8_t)s[k];
    MEM8(buf + k) = 0;
    a = buf;
    ds_call(sub_0006EDD0, MEM32(MEM32(me + 4) + 0x48) + 0x6C * i, 0, 1, &a);
}
/* State 0x2A, which follows both: the figures of the last mission of the game
 * this front end was made for. Nothing there is ours after a Game Over: the
 * end. After a victory its words and figures are replaced by ours. */
extern void sub_003B2AE0_orig(void);
void sub_003B2AE0(void)
{
    uint32_t me = g_ecx, d = MEM32(me + 0x10); const char *name = "", *b, *c, *e = getenv("DS_MISSION");
    int m = e ? atoi(e) : 0, medal, first, n, i, next = R.medal < 3 ? R.medal + 1 : 0, k = 0, lost = -1; float t, goal = 0; char s[256], acc[16], up[40];
    if (ds_gameover_on == 1) { leave(); g_esp += 4; return; }
    if (!ds_gameover_on) { sub_003B2AE0_orig(); return; }
    MEM32(d + 0x3678) = (uint32_t)R.medal + 1; MEM32(d + 0x367C) = 0;       /* 1 none, 2 to 4 bronze to gold */
    first = MEM8(d + 0x55);
    sub_003B2AE0_orig();
    n = MEM8(d + 0x55) - first;
    if (n < 9) return;
    ds_campaign_info(m, &name, &b, &c, &medal, &t);
    for (i = 0; name[i] && i < 39; i++) up[i] = (char)toupper((unsigned char)name[i]);
    up[i] = 0;
    put(me, first, up);
    put(me, first + 2, "Completion time\nEnemies destroyed\nShot accuracy\nLives lost\nPrestige");
    if (R.shots > 0) sprintf(acc, "%d%%", R.hits >= R.shots ? 100 : R.hits * 100 / R.shots); else strcpy(acc, "-");
    if (next) ds_campaign_goal(m, next, &goal, &k, &lost);
#define MET(ok) (!next ? 1 : (ok) ? 2 : 3)
    sprintf(s, "%c%d:%02d\n%c%d\n\x01%s\n%c%d\n\x01%d", MET(R.t <= goal), (int)R.t / 60, (int)R.t % 60, MET(R.kills >= k), R.kills, acc,
            lost < 0 ? 1 : MET(R.lost <= lost), R.lost, R.prestige);
    put(me, first + 3, s);
    if (next) {
        i = sprintf(s, "%d:%02d\n%d\n-\n", (int)goal / 60, (int)goal % 60, k);
        if (lost < 0) sprintf(s + i, "-\n-"); else sprintf(s + i, "%d\n-", lost);
        put(me, first + 4, s); put(me, first + 5, "FOR NEXT MEDAL");
    } else { put(me, first + 4, ""); put(me, first + 5, ""); }
    if (!R.medal) put(me, first + 6, "NO MEDAL AWARDED");
    else {                                      /* bronze, silver, gold */
        static const unsigned char tint[3][3] = { {214, 140, 82}, {208, 214, 224}, {255, 208, 64} };
        for (i = 0; i < 3; i++) MEM8(MEM32(MEM32(me + 4) + 0x48) + 0x6C * (first + 6) + 0x20 + i) = tint[R.medal - 1][i];
    }
    for (i = 7; i < n - 1; i++) put(me, first + i, "");
    put(me, first + n - 1, "PRESS A TO CONTINUE");
}
