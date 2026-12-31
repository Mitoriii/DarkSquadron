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
        while (!(hd.dwFlags & WHDR_DONE) && mine == want) {
            int still = GetTickCount() - beat > 500;
            if (still != paused) { paused = still; if (still) waveOutPause(wo); else waveOutRestart(wo); }
            Sleep(10);
        }
        waveOutReset(wo); waveOutUnprepareHeader(wo, &hd, sizeof hd); waveOutClose(wo); free(pcm);
    }
}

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
