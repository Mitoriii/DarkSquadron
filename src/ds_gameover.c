/* The prototype's own Game Over screen, brought back (an addition).
 *
 * The prototype still holds the front end of the game it was made from: its
 * code, its level (frontend_lvl/01) and its music (mus_game_over). That front
 * end has a "game over" state, 0x2B, which it opened by itself when a mission
 * was lost with no craft left. No mission of the prototype ever led there.
 * A lost mission does now: the front end is started in a process of its own,
 * as the bridge is, its first change of state is sent to 0x2B, and leaving
 * the screen starts the mission again. */
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include "recomp/gen/recomp_types.h"
#include "ds_game.h"

#define GAME_OVER 0x2B

extern void xbox_FramebufferWindowRestart(const char *contents, const char *label);
extern int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t);

int ds_gameover_on;                     /* this process is the Game Over screen */

/* From a lost mission (0 to 7, set in DS_MISSION for the way back). */
void ds_gameover_open(int mission)
{
    char b[16]; sprintf(b, "%d", mission);
    SetEnvironmentVariableA("DS_MISSION", b); SetEnvironmentVariableA("DS_GAMEOVER", "1");
    fprintf(stderr, "[GAMEOVER] opening\n"); fflush(stderr);
    xbox_FramebufferWindowRestart("frontend:1", "");
}
/* Before the game reads anything. */
void ds_gameover_boot(void)
{
    const char *e = getenv("DS_GAMEOVER"); FILE *f;
    if (!e || atoi(e) != 1) return;
    f = fopen("game\\startlvl.txt", "w");
    if (f) { fprintf(f, "frontend:1\n"); fclose(f); }
    ds_gameover_on = 1;
    _putenv("DS_CAMPAIGN=0"); _putenv("DS_HIDE_DEBUG_TEXT=1");
}

static void again(void)                 /* the mission starts over */
{
    static int gone; const char *m = getenv("DS_MISSION"), *name = "", *b, *c; int medal; float t;
    if (gone) return;
    gone = 1;
    ds_campaign_info(m ? atoi(m) : 0, &name, &b, &c, &medal, &t);
    SetEnvironmentVariableA("DS_GAMEOVER", "0"); SetEnvironmentVariableA("DS_CAMPAIGN", "1");
    SetEnvironmentVariableA("DS_HIDE_DEBUG_TEXT", NULL);
    fprintf(stderr, "[GAMEOVER] closing\n"); fflush(stderr);
    xbox_FramebufferWindowRestart("", name);
}
/* ecx = the front end, (state, how): change of state. */
extern void sub_003A5F80_orig(void);
void sub_003A5F80(void)
{
    static int n;
    if (ds_gameover_on) {
        if (n++) { again(); g_esp += 12; return; }
        MEM32(g_esp + 4) = GAME_OVER;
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
/* State 0x2A, which follows: the figures of the last mission of the game this
 * front end was made for. Nothing there is ours: the end. */
extern void sub_003B2AE0_orig(void);
void sub_003B2AE0(void)
{
    if (ds_gameover_on) { again(); g_esp += 4; return; }
    sub_003B2AE0_orig();
}
