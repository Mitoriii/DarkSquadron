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

#define GAME_OVER 0x2B
#define VICTORY   0x28
#define FIGURES   0x2A

extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
extern int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t);

extern int ds_campaign_goal(int i, int medal, float *t, int *kills, int *lost);
extern void sub_0001AA00(void);         /* gsys malloc: ecx name, edx line, (size, flags) */
extern void sub_0006EDD0(void);         /* ecx = a text of the page, (characters) */

int ds_gameover_on;                     /* this process is the Game Over screen, or with 2 the victory screen */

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
/* ecx = the front end, (state, how): change of state. */
extern void sub_003A5F80_orig(void);
void sub_003A5F80(void)
{
    static int n;
    if (ds_gameover_on && !(ds_gameover_on == 2 && n == 1 && MEM32(g_esp + 4) == FIGURES)) {
        if (n++) { leave(); g_esp += 12; return; }
        MEM32(g_esp + 4) = ds_gameover_on == 2 ? VICTORY : GAME_OVER;
    }
    sub_003A5F80_orig();
}
/* State 0x2B: the title and the music, for the seconds at +8 of its data. */
#define TITLE_TIME 6.0f
extern void sub_003B3F80_orig(void);
void sub_003B3F80(void)
{
    uint32_t me = g_ecx;
    sub_003B3F80_orig();
    if (ds_gameover_on) MEMF(MEM32(me + 0x10) + 8) = TITLE_TIME;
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
