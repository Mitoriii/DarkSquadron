/* Star Wars: Dark Squadron - what the hand-written files share. */
#ifndef DS_GAME_H
#define DS_GAME_H
#include <stdint.h>

/* Lines of text drawn by the game's own text system (ds_fixes.c). */
#define DS_LINES 18
#define DS_LINE_RADIO   0       /* first line of a two-line radio message */
#define DS_LINE_TITLE   1
#define DS_LINE_SUB     2
#define DS_LINE_LABEL   3       /* 3..8: left column of the results */
#define DS_LINE_VALUE   9       /* 9..14: right column */
#define DS_LINE_MEDAL   15
#define DS_LINE_CLOCK   16
#define DS_LINE_RADIO2  17      /* the line above "Prestige"; a one-line message goes here */
#define DS_ROWS         6
extern char ds_line_text[DS_LINES][160];
void ds_line_colour(int line, unsigned r, unsigned g, unsigned b);
/* A line of one's own, outside a mission: hidden until byte +1 is set. */
uint32_t ds_line_new(float x, float y, int justify, float scale);      /* 0..1 of the screen; justify 0 left, 2 centre, 3 right */
void ds_line_set(uint32_t line, const char *s);
void ds_line_free(uint32_t line);
void ds_lines_hide(void);                                  /* until the next frame of play */

/* Call a game function: ecx, edx, then stack arguments (first one lowest). */
uint32_t ds_call(void (*fn)(void), uint32_t c, uint32_t d, int n, const uint32_t *a);

/* Hooks the campaign installs. */
extern void (*ds_kill_hook)(uint32_t obj, uint32_t type, uint32_t serial, uint32_t team, int by_player);
extern void (*ds_frame_hook)(void);

extern int ds_sublevel;
extern uint32_t ds_player0;

/* ds_campaign.c */
int  ds_campaign_on(void);
void ds_campaign_level(int sublevel, int load_number);     /* from the level loader */
int  ds_campaign_script_goto(int sublevel);                /* the level's script asks for another sub-level; 1 = handled */
void ds_campaign_player_destroyed(int lives_before);
int  ds_campaign_keep_running(void);                       /* 1 = ignore the request to leave the level that follows */
int  ds_campaign_level_end(int success);                   /* the game ends the level by itself; 1 = handled */
void ds_note_handler(uint32_t obj, uint32_t handler);      /* seen in a real hit */
void ds_campaign_world(void);                              /* the level's records are listed, nothing is created yet */
int  ds_object_type(uint32_t obj, uint32_t *serial);       /* type of a live object's level record, -1 = none */
void ds_campaign_record(uint32_t dat);                     /* an object is about to be set up from this level record */
int  ds_campaign_hit(uint32_t obj, uint32_t dat, uint32_t hit);    /* 0 = this hit does nothing */
extern int ds_team_override;                               /* player 0's team, 0 = the level's own */
#endif
