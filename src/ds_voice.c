/* The radio voice of the missions: voices\<the line's words>.ogg, played by
 * the program itself beside the game's own sound. tools/voices makes the
 * files; without one, the line is only text.
 *
 * ds_voice_say() starts a line (and cuts the one before) and returns how long
 * it lasts; ds_voice_beat() is called with every frame the mission runs: when
 * the frames stop (pause menu, loading), the voice waits for them. */
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

int ds_voice_on = 1;                    /* OPTIONS in the main menu */
static volatile LONG speaking;          /* a line is being spoken: the music steps back */
static volatile LONG want;              /* the line asked for, counted */
static volatile DWORD beat;
static char path[MAX_PATH];
static CRITICAL_SECTION lock;
static HANDLE wake;

void ds_voice_beat(void) { beat = GetTickCount(); }

static void voice_name(const char *s, char *o)          /* as name() in tools/voices/lines.py */
{
    int n = 0, gap = 0;
    for (; *s && n < 60; s++) {
        int c = (unsigned char)*s; if (c >= 'A' && c <= 'Z') c += 32;
        if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) { if (gap && n) o[n++] = '-'; gap = 0; if (n < 60) o[n++] = (char)c; }
        else gap = 1;
    }
    while (n && o[n - 1] == '-') n--;
    o[n] = 0;
}

static DWORD WINAPI voice_run(LPVOID u)
{
    (void)u;
    for (;;) {
        char p[MAX_PATH]; LONG mine; int ch, rate, n, paused = 0; short *pcm = NULL; WAVEFORMATEX wf; WAVEHDR hd; HWAVEOUT wo;
        WaitForSingleObject(wake, INFINITE);
        EnterCriticalSection(&lock); strcpy(p, path); mine = want; LeaveCriticalSection(&lock);
        n = stb_vorbis_decode_filename(p, &ch, &rate, &pcm);
        if (n <= 0) continue;
        memset(&wf, 0, sizeof wf); wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = (WORD)ch; wf.nSamplesPerSec = rate; wf.wBitsPerSample = 16; wf.nBlockAlign = (WORD)(ch * 2); wf.nAvgBytesPerSec = rate * ch * 2;
        if (waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL)) { free(pcm); continue; }
        memset(&hd, 0, sizeof hd); hd.lpData = (LPSTR)pcm; hd.dwBufferLength = n * ch * 2;
        waveOutPrepareHeader(wo, &hd, sizeof hd);
        waveOutWrite(wo, &hd, sizeof hd);
        speaking = 1;
        while (!(hd.dwFlags & WHDR_DONE) && mine == want) {
            int still = GetTickCount() - beat > 500;
            if (still != paused) { paused = still; if (still) waveOutPause(wo); else waveOutRestart(wo); }
            Sleep(10);
        }
        speaking = 0;
        waveOutReset(wo); waveOutUnprepareHeader(wo, &hd, sizeof hd); waveOutClose(wo); free(pcm);
    }
}

void ds_voice_stop(void) { InterlockedIncrement(&want); }

float ds_voice_say(const char *s)
{
    static int state; char n[64], p[MAX_PATH]; stb_vorbis *v; float t; int err;
    if (!ds_voice_on || state < 0) return 0;
    voice_name(s, n);
    snprintf(p, sizeof p, "voices\\%s.ogg", n);
    v = stb_vorbis_open_filename(p, &err, NULL);
    if (!v) { fprintf(stderr, "[VOICE] no %s\n", p); return 0; }
    t = stb_vorbis_stream_length_in_seconds(v);
    stb_vorbis_close(v);
    if (!state) {
        if (getenv("RECOMP_MUTE")) { state = -1; return 0; }
        InitializeCriticalSection(&lock);
        wake = CreateEventA(NULL, FALSE, FALSE, NULL);
        state = 1;
        CloseHandle(CreateThread(NULL, 0, voice_run, NULL, 0, NULL));
    }
    EnterCriticalSection(&lock); strcpy(path, p); want++; LeaveCriticalSection(&lock);
    ds_voice_beat();
    SetEvent(wake);
    return t;
}

/* Music: music\\mission-<number>.ogg during that mission and music\\pause.ogg
 * while the pause menu is open, when the files are there. Each plays in a loop
 * (from the sample its LOOPSTART tag gives, else from the start). The mission's
 * steps back while the radio speaks; when the menu opens it fades out and waits
 * where it was, and the menu's own fades in, always from its beginning; and
 * the other way round when the game goes on. */
extern int ds_pause_open(void);         /* ds_campaign.c */
int ds_game_music_on = 1;               /* OPTIONS in the main menu */
enum { TUNE_FR = 2048 };
typedef struct { stb_vorbis *v; unsigned loop; float vol, full; } tune_t;
static volatile LONG tune_end; static int tune_n = -1;

static int tune_open(tune_t *t, const char *p, float full, unsigned *rate)
{
    int err = 0, i; stb_vorbis_comment c; stb_vorbis_info vi;
    memset(t, 0, sizeof *t); t->full = full;
    t->v = stb_vorbis_open_filename(p, &err, NULL);
    if (!t->v) { if (GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES) { fprintf(stderr, "[MUSIC] %s is not an Ogg Vorbis file with sound alone (error %d): left out\n", p, err); fflush(stderr); } return 0; }
    vi = stb_vorbis_get_info(t->v); c = stb_vorbis_get_comment(t->v);
    if (*rate && vi.sample_rate != *rate) { fprintf(stderr, "[MUSIC] %s is not at %u Hz like the other: left out\n", p, *rate); stb_vorbis_close(t->v); t->v = NULL; return 0; }
    *rate = vi.sample_rate;
    for (i = 0; i < c.comment_list_length; i++) if (!_strnicmp(c.comment_list[i], "LOOPSTART=", 10)) t->loop = (unsigned)strtoul(c.comment_list[i] + 10, NULL, 10);
    if (t->loop >= stb_vorbis_stream_length_in_samples(t->v)) t->loop = 0;
    stb_vorbis_seek_start(t->v);
    fprintf(stderr, "[MUSIC] %s: %.1f s, loops from %.1f s\n", p, stb_vorbis_stream_length_in_seconds(t->v), (double)t->loop / vi.sample_rate); fflush(stderr);
    return 1;
}
/* A block of it added to `mix`, its volume going to `to` by `step` a sample. */
static void tune_add(tune_t *t, int *mix, float to, float step)
{
    static short b[TUNE_FR * 2]; int n, k, rewound = 0;
    if (!t->v || (to <= 0 && t->vol <= 0)) return;      /* silent: it stays where it is */
    for (n = 0; n < TUNE_FR; ) {
        k = stb_vorbis_get_samples_short_interleaved(t->v, 2, b + n * 2, (TUNE_FR - n) * 2);
        if (k > 0) { n += k; rewound = 0; continue; }
        if (rewound++) break;
        if (!t->loop || !stb_vorbis_seek(t->v, t->loop)) stb_vorbis_seek_start(t->v);
    }
    memset(b + n * 2, 0, (TUNE_FR - n) * 2 * sizeof *b);
    for (n = 0; n < TUNE_FR; n++) {
        if (t->vol < to) { t->vol += step; if (t->vol > to) t->vol = to; } else if (t->vol > to) { t->vol -= step; if (t->vol < to) t->vol = to; }
        mix[n * 2] += (int)(b[n * 2] * t->vol); mix[n * 2 + 1] += (int)(b[n * 2 + 1] * t->vol);
    }
}
static DWORD WINAPI tune_run(LPVOID u)
{
    enum { NB = 4 };
    static short buf[NB][TUNE_FR * 2]; static int mix[TUNE_FR * 2]; static tune_t game, menu;
    WAVEHDR hd[NB]; WAVEFORMATEX wf; HWAVEOUT wo = NULL; char p[MAX_PATH]; int i, n, was = 0, log = getenv("DS_MUSICLOG") != NULL; unsigned rate = 0; float full = 0.62f;
    (void)u;
    if (getenv("DS_MUSIC_VOLUME")) full = (float)atof(getenv("DS_MUSIC_VOLUME"));
    snprintf(p, sizeof p, tune_n == 99 ? "menu\\music.ogg" : "music\\mission-%d.ogg", tune_n);       /* 99: the bridge */
    if (tune_n > 0) tune_open(&game, p, full, &rate);
    tune_open(&menu, "music\\pause.ogg", full * 1.3f, &rate);
    if (!game.v && !menu.v) return 0;
    memset(&wf, 0, sizeof wf); wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = rate; wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = rate * 4;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL)) { fprintf(stderr, "[MUSIC] no sound device\n"); return 0; }
    memset(hd, 0, sizeof hd);
    for (i = 0; i < NB; i++) { hd[i].lpData = (LPSTR)buf[i]; hd[i].dwBufferLength = sizeof buf[i]; waveOutPrepareHeader(wo, &hd[i], sizeof hd[i]); hd[i].dwFlags |= WHDR_DONE; }
    for (i = 0; ; i = (i + 1) % NB) {
        int open = ds_pause_open(), still = GetTickCount() - beat > 500;       /* no frames and no menu: loading */
        while (!(hd[i].dwFlags & WHDR_DONE)) Sleep(5);
        if (open && !was && menu.v && menu.vol <= 0) stb_vorbis_seek_start(menu.v);
        was = open;
        memset(mix, 0, sizeof mix);
        tune_add(&game, mix, tune_end || open || still ? 0 : speaking ? game.full * 0.5f : game.full, full / (rate * (tune_end ? 2.0f : 0.7f)));
        tune_add(&menu, mix, open && !tune_end ? menu.full : 0, menu.full / (rate * (open ? 1.5f : 0.8f)));
        for (n = 0; n < TUNE_FR * 2; n++) buf[i][n] = (short)(mix[n] > 32767 ? 32767 : mix[n] < -32768 ? -32768 : mix[n]);
        if (log) { static DWORD t; if (GetTickCount() - t > 250) { t = GetTickCount(); fprintf(stderr, "[MUSIC] game %.2f at %.1f s, menu %.2f at %.1f s%s\n", game.vol, game.v ? stb_vorbis_get_sample_offset(game.v) / (float)rate : 0, menu.vol, menu.v ? stb_vorbis_get_sample_offset(menu.v) / (float)rate : 0, open ? ", paused" : ""); fflush(stderr); } }
        waveOutWrite(wo, &hd[i], sizeof hd[i]);
    }
}

void ds_game_music(int mission)         /* 1 to 7, 0 = free flight: the pause menu's only */
{
    if (tune_n >= 0 || (!ds_game_music_on && mission != 99) || getenv("RECOMP_MUTE")) return;
    tune_n = mission; ds_voice_beat();
    CloseHandle(CreateThread(NULL, 0, tune_run, NULL, 0, NULL));
}
void ds_game_music_end(void) { tune_end = 1; }
