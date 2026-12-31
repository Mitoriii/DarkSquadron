/* The main menu: shown in the game's window before the game itself starts.
 *
 * START opens the bridge (ds_bridge.c) or, without its data, lists the eight
 * missions with the medals won; FREE FLIGHT the levels
 * without missions; OPTIONS the renderer, full screen, the menu's music
 * and the radio voices.
 * The choice is passed on the way Launch.bat used to: environment variables
 * and game\startlvl.txt. The process that a mission change starts has
 * DS_MENU=0 and goes straight to its level; "Main menu" in the F1 list sets
 * DS_MENU=1 again, "Abort mission" DS_MENU=2 (the menu, on the missions).
 *
 * The text is in the game's own font (FranklinGotCdITC_24_400_N), read from
 * the player's copy of data\bootData.data; nothing of it is kept here.
 * Files, all optional, next to the program:
 *   menu\background.png   the picture behind the menu (any size, stretched)
 *   menu\logo.png         the logo, with transparency
 *   menu\music.ogg        played in a loop
 *   menu\scene1.png ...   up to 8 pictures for the middle of the title
 *                         screen, shown in turn
 *   menu\video.mjpeg      a film shown there instead, in a loop: JPEG pictures
 *                         one after the other, 24 a second, no sound
 * Without a background a plain dark panelled one is drawn. */
#include <windows.h>
#include <mmsystem.h>
#include <xinput.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "ds_game.h"

#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"
#define STB_VORBIS_NO_PUSHDATA_API
#include "stb_vorbis.c"
#undef L
#undef C
#undef R

#define W 1280
#define H 960

extern void (*xbox_fb_premenu)(HWND hwnd, HDC hdc);
extern int (*xbox_fb_premenu_msg)(HWND hwnd, UINT m, WPARAM w, LPARAM l);
extern void xbox_FramebufferWindowStart(void);
extern int xbox_FramebufferWindowFullscreen(int toggle);
extern DWORD xbox_HostPadGetState(DWORD, XINPUT_STATE *);
extern int ds_campaign_info(int i, const char **name, const char **brief, const char **craft, int *medal, float *t);

static uint32_t *canvas, *backdrop;             /* W x H, 0x00RRGGBB */

/* ---- options --------------------------------------------------------------- */
#define OPTIONS_FILE "game\\options.txt"
static struct { int software, fullscreen, music, tunes, voices; } opt = { 0, 0, 1, 1, 1 };
extern int ds_voice_on, ds_game_music_on;
void ds_menu_music_in_game(void) { extern void ds_game_music(int); if (opt.music) ds_game_music(99); }      /* the bridge keeps the menu's music */
static void options_load(void)
{
    FILE *f = fopen(OPTIONS_FILE, "r"); char ln[80]; int v;
    if (!f) return;
    while (fgets(ln, sizeof ln, f)) {
        if (sscanf(ln, "software=%d", &v) == 1) opt.software = v != 0;
        if (sscanf(ln, "fullscreen=%d", &v) == 1) opt.fullscreen = v != 0;
        if (sscanf(ln, "music=%d", &v) == 1) opt.music = v != 0;
        if (sscanf(ln, "gamemusic=%d", &v) == 1) opt.tunes = v != 0;
        if (sscanf(ln, "voices=%d", &v) == 1) opt.voices = v != 0;
    }
    fclose(f);
}
static void options_save(void)
{
    FILE *f = fopen(OPTIONS_FILE, "w");
    if (!f) return;
    fprintf(f, "software=%d\nfullscreen=%d\nmusic=%d\ngamemusic=%d\nvoices=%d\n", opt.software, opt.fullscreen, opt.music, opt.tunes, opt.voices);
    fclose(f);
}

/* ---- the game's font --------------------------------------------------------
 * data\bootData.dir gives the place of "font" in bootData.data: 8 bytes of
 * checksum, then a zlib stream. Unpacked, for the first font: from 0xCE one
 * 16-byte record a glyph, big-endian (page, x0, y0, x1, y1: 16 bits each;
 * height above the baseline, then the three widths a, b, c as in Windows'
 * ABC widths: 8 bits each; character code), 0x109 of them; at 0x1200 the
 * glyphs, 1024 x 256, 8 bits a pixel, in the console's swizzled order. */
#define FW 1024
#define FH 256
static struct { short x0, y0, x1, y1; signed char top, a, c; unsigned char b, on; } glyph[256];
static unsigned char *atlas;
static int font_load(void)
{
    FILE *f = fopen("game\\data\\bootData.dir", "r"); char ln[256], nm[80]; long off = -1, len = 0, o, l;
    unsigned char *z, *r; int n = 0, k, x, y;
    if (!f) return 0;
    while (fgets(ln, sizeof ln, f)) if (sscanf(ln, "%79s %ld %ld", nm, &o, &l) == 3 && !strcmp(nm, "font")) { off = o; len = l; }
    fclose(f);
    if (off < 0 || len < 16 || len > 0x1000000 || !(f = fopen("game\\data\\bootData.data", "rb"))) return 0;
    z = malloc((size_t)len);
    if (!z || fseek(f, off, SEEK_SET) || fread(z, 1, (size_t)len, f) != (size_t)len) { free(z); fclose(f); return 0; }
    fclose(f);
    r = (unsigned char *)stbi_zlib_decode_malloc_guesssize((const char *)z + 8, (int)len - 8, 400000, &n);
    free(z);
    if (!r || n < 0x1200 + FW * FH || !(atlas = malloc(FW * FH))) { free(r); return 0; }
    for (k = 0; k < 0x109; k++) {
        const unsigned char *e = r + 0xCE + 16 * k; int c = e[14] << 8 | e[15];
        if (c <= 32 || c > 255 || glyph[c].on) continue;
        glyph[c].x0 = (short)(e[2] << 8 | e[3]); glyph[c].y0 = (short)(e[4] << 8 | e[5]);
        glyph[c].x1 = (short)(e[6] << 8 | e[7]); glyph[c].y1 = (short)(e[8] << 8 | e[9]);
        if (glyph[c].x0 < 0 || glyph[c].y0 < 0 || glyph[c].x1 > FW || glyph[c].y1 > FH || glyph[c].x1 <= glyph[c].x0 || glyph[c].y1 <= glyph[c].y0) continue;
        glyph[c].top = (signed char)e[10]; glyph[c].a = (signed char)e[11]; glyph[c].b = e[12]; glyph[c].c = (signed char)e[13]; glyph[c].on = 1;
    }
    for (y = 0; y < FH; y++) for (x = 0; x < FW; x++) {     /* x and y bits in turn, 8 of each; the last two bits of x on top */
        unsigned s = 0; int b;
        for (b = 0; b < 8; b++) s |= (unsigned)(x >> b & 1) << (2 * b) | (unsigned)(y >> b & 1) << (2 * b + 1);
        s |= (unsigned)(x >> 8) << 16;
        atlas[y * FW + x] = r[0x1200 + s];
    }
    free(r);
    return glyph['A'].on;
}

static void put(int x, int y, unsigned rgb, int a)      /* a: 0 to 256 */
{
    uint32_t *d, v; unsigned rb, g;
    if (x < 0 || y < 0 || x >= W || y >= H || a <= 0) return;
    d = &canvas[y * W + x]; v = *d;
    rb = ((v & 0xFF00FF) * (256 - a) + (rgb & 0xFF00FF) * a) >> 8 & 0xFF00FF;
    g = ((v & 0xFF00) * (256 - a) + (rgb & 0xFF00) * a) >> 8 & 0xFF00;
    *d = rb | g;
}
static float text_width(const char *s, float k)
{
    float w = 0;
    for (; *s; s++) { int c = (unsigned char)*s; w += glyph[c].on ? glyph[c].a + glyph[c].b + glyph[c].c : 8; }
    return w * k;
}
static void text_at(const char *s, float x, float base, float k, unsigned rgb, int alpha)
{
    for (; *s; s++) {
        int c = (unsigned char)*s, px, py; float gx, gy, gw, gh;
        if (!glyph[c].on) { x += 8 * k; continue; }
        gx = x + (glyph[c].a - 1) * k; gy = base - glyph[c].top * k;
        gw = (float)(glyph[c].x1 - glyph[c].x0); gh = (float)(glyph[c].y1 - glyph[c].y0);
        for (py = (int)floorf(gy); py < gy + gh * k; py++) for (px = (int)floorf(gx); px < gx + gw * k; px++) {
            float u = (px + 0.5f - gx) / k - 0.5f, v = (py + 0.5f - gy) / k - 0.5f, fu, fv, t = 0; int iu = (int)floorf(u), iv = (int)floorf(v), i;
            fu = u - iu; fv = v - iv;
            for (i = 0; i < 4; i++) {
                int tx = iu + (i & 1), ty = iv + (i >> 1);
                if (tx < 0 || ty < 0 || tx >= gw || ty >= gh) continue;
                t += atlas[(glyph[c].y0 + ty) * FW + glyph[c].x0 + tx] * (i & 1 ? fu : 1 - fu) * (i >> 1 ? fv : 1 - fv);
            }
            put(px, py, rgb, (int)(t * alpha / 255.0f));
        }
        x += (glyph[c].a + glyph[c].b + glyph[c].c) * k;
    }
}
/* align: 0 left, 1 centred, 2 right; with the soft shadow the game gives its text */
static void text(const char *s, float x, float base, float k, unsigned rgb, int align)
{
    if (align) x -= text_width(s, k) * (align == 1 ? 0.5f : 1.0f);
    text_at(s, x + 2, base + 2, k, 0, 150); text_at(s, x + 4, base + 4, k, 0, 110);
    text_at(s, x, base, k, rgb, 256);
}
/* An entry of a menu: its shadow falls further, a quarter of a capital's height
 * to the right and down, and lets the picture show through. */
#define DROP 7.5f
#define DROP_A 145
static void entry(const char *s, float x, float base, float k, unsigned rgb, int align)
{
    if (align) x -= text_width(s, k) * (align == 1 ? 0.5f : 1.0f);
    text_at(s, x + DROP * k, base + DROP * k, k, 0, DROP_A);
    text_at(s, x, base, k, rgb, 256);
}
static void shade(int x0, int y0, int x1, int y1, unsigned rgb, int a)
{
    int x, y;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) put(x, y, rgb, a);
}

/* ---- pictures --------------------------------------------------------------- */
static unsigned char *logo; static int logo_w, logo_h;
static void backdrop_make(void)
{
    int w = 0, h = 0, n, x, y, i; unsigned char *p = stbi_load("menu\\background.png", &w, &h, &n, 3);
    for (y = 0; y < H; y++) for (x = 0; x < W; x++) {
        float c[3], dx = (x - W / 2) / (W * 0.5f), dy = (y - H / 2) / (H * 0.5f), v = 0.88f - 0.30f * (dx * dx + dy * dy) * 0.5f;
        if (p) {
            float u = (x + 0.5f) * w / W - 0.5f, t = (y + 0.5f) * h / H - 0.5f, fu, ft; int iu = (int)floorf(u), it = (int)floorf(t);
            fu = u - iu; ft = t - it; c[0] = c[1] = c[2] = 0;
            for (i = 0; i < 4; i++) {
                int tx = iu + (i & 1), ty = it + (i >> 1); float q = (i & 1 ? fu : 1 - fu) * (i >> 1 ? ft : 1 - ft);
                tx = tx < 0 ? 0 : tx >= w ? w - 1 : tx; ty = ty < 0 ? 0 : ty >= h ? h - 1 : ty;
                for (n = 0; n < 3; n++) c[n] += p[(ty * w + tx) * 3 + n] * q;
            }
        } else {                                    /* plates, 160 x 120, with a dark joint and a lit edge */
            int px = x % 160, py = y % 120; unsigned k = (unsigned)(x / 160 * 73 + y / 120 * 151) * 2654435761u >> 28;
            float g = 30 + k * 1.2f; if (px < 3 || py < 3) g = 12; else if (px < 5 || py < 5) g += 14;
            c[0] = c[1] = g; c[2] = g * 1.06f;
        }
        backdrop[y * W + x] = (uint32_t)(c[0] * v) << 16 | (uint32_t)(c[1] * v) << 8 | (uint32_t)(c[2] * v);
    }
    fprintf(stderr, "[MENU] background: %s\n", p ? "menu\\background.png" : "none, drawing a plain one");
    stbi_image_free(p);
}
/* The logo scaled down to w pixels wide, each pixel the average of what it covers. */
typedef struct { int w, h; uint32_t *px; } sprite_t;
static sprite_t logo_scaled(int w)
{
    sprite_t s = { 0 }; int x, y, i, j;
    if (!logo) return s;
    s.w = w; s.h = (int)((long long)w * logo_h / logo_w); s.px = malloc((size_t)s.w * s.h * 4);
    if (!s.px) { s.w = 0; return s; }
    for (y = 0; y < s.h; y++) for (x = 0; x < s.w; x++) {
        int x0 = x * logo_w / s.w, x1 = (x + 1) * logo_w / s.w, y0 = y * logo_h / s.h, y1 = (y + 1) * logo_h / s.h; unsigned r = 0, g = 0, b = 0, a = 0, n = 0;
        if (x1 <= x0) x1 = x0 + 1; if (y1 <= y0) y1 = y0 + 1;
        for (j = y0; j < y1; j++) for (i = x0; i < x1; i++) { const unsigned char *q = logo + (j * logo_w + i) * 4; r += q[0] * q[3]; g += q[1] * q[3]; b += q[2] * q[3]; a += q[3]; n++; }
        s.px[y * s.w + x] = a ? (a / n) << 24 | (r / a) << 16 | (g / a) << 8 | (b / a) : 0;
    }
    return s;
}
static void sprite(const sprite_t *s, int x0, int y0)
{
    int x, y;
    for (y = 0; y < s->h; y++) for (x = 0; x < s->w; x++) { uint32_t v = s->px[y * s->w + x]; int a = (int)(v >> 24); put(x0 + x, y0 + y, v & 0xFFFFFF, a + (a >> 7)); }
}

/* ---- music ------------------------------------------------------------------ */
static volatile LONG music_stop, music_on; static HANDLE music_thread;
static DWORD WINAPI music_run(LPVOID u)
{
    enum { NB = 4, FR = 4096 };
    static short buf[NB][FR * 2]; WAVEHDR hd[NB]; WAVEFORMATEX wf; HWAVEOUT wo = NULL; int err = 0, i, k, n; float vol = 0; unsigned loop = 0;
    stb_vorbis *v = stb_vorbis_open_filename("menu\\music.ogg", &err, NULL); stb_vorbis_info vi;
    (void)u;
    if (!v) { fprintf(stderr, "[MENU] no menu\\music.ogg\n"); return 0; }
    vi = stb_vorbis_get_info(v);
    {   /* a LOOPSTART tag (in samples): what comes before it is played once */
        stb_vorbis_comment c = stb_vorbis_get_comment(v);
        for (i = 0; i < c.comment_list_length; i++) if (!_strnicmp(c.comment_list[i], "LOOPSTART=", 10)) loop = (unsigned)strtoul(c.comment_list[i] + 10, NULL, 10);
        if (loop >= stb_vorbis_stream_length_in_samples(v)) loop = 0;
        stb_vorbis_seek_start(v);
    }
    memset(&wf, 0, sizeof wf); wf.wFormatTag = WAVE_FORMAT_PCM; wf.nChannels = 2; wf.nSamplesPerSec = vi.sample_rate; wf.wBitsPerSample = 16; wf.nBlockAlign = 4; wf.nAvgBytesPerSec = vi.sample_rate * 4;
    if (waveOutOpen(&wo, WAVE_MAPPER, &wf, 0, 0, CALLBACK_NULL)) { fprintf(stderr, "[MENU] no sound device for the music\n"); stb_vorbis_close(v); return 0; }
    memset(hd, 0, sizeof hd);
    for (i = 0; i < NB; i++) { hd[i].lpData = (LPSTR)buf[i]; hd[i].dwBufferLength = sizeof buf[i]; waveOutPrepareHeader(wo, &hd[i], sizeof hd[i]); hd[i].dwFlags |= WHDR_DONE; }
    fprintf(stderr, "[MENU] music: %u Hz, %.1f s, loops from %.1f s\n", vi.sample_rate, stb_vorbis_stream_length_in_seconds(v), (double)loop / vi.sample_rate); fflush(stderr);
    for (i = 0; ; i = (i + 1) % NB) {
        int rewound = 0;
        while (!(hd[i].dwFlags & WHDR_DONE)) Sleep(5);
        if (music_stop && vol <= 0) break;
        for (n = 0; n < FR; ) {                     /* past the end it goes on from the loop point, without a gap */
            k = stb_vorbis_get_samples_short_interleaved(v, 2, buf[i] + n * 2, (FR - n) * 2);
            if (k <= 0) { if (rewound++) break; if (!loop || !stb_vorbis_seek(v, loop)) stb_vorbis_seek_start(v); } else { n += k; rewound = 0; }
        }
        for (; n < FR; n++) buf[i][n * 2] = buf[i][n * 2 + 1] = 0;
        for (n = 0; n < FR; n++) {                  /* in within a tenth of a second, out within half of one */
            if (music_stop || !music_on) { vol -= 1.0f / 22050; if (vol < 0) vol = 0; } else { vol += 1.0f / 4410; if (vol > 1) vol = 1; }
            buf[i][n * 2] = (short)(buf[i][n * 2] * vol); buf[i][n * 2 + 1] = (short)(buf[i][n * 2 + 1] * vol);
        }
        waveOutWrite(wo, &hd[i], sizeof hd[i]);
    }
    for (i = 0; i < NB; i++) { while (!(hd[i].dwFlags & WHDR_DONE)) Sleep(5); waveOutUnprepareHeader(wo, &hd[i], sizeof hd[i]); }
    waveOutClose(wo); stb_vorbis_close(v);
    return 0;
}

/* ---- the screens ------------------------------------------------------------ */
enum { S_TITLE, S_MISSIONS, S_FREE, S_OPTIONS };
static const char *const free_name[] = { "City", "AT-ST", "Sunset", "Night desert", "Space battle" };
static const char *const free_level[] = { "", "prototype01:2", "prototype01:4", "prototype01:5", "prototype01:8" };
static int screen, sel, sel_title, done, mission_n; static int hit_x0, hit_x1, hit_y, hit_h, hit_n;
static int choice_mission = -1, choice_free = -1, choice_bridge;
static HANDLE ev_done;

extern int ds_bridge_available(void);   /* ds_bridge.c */
extern void ds_bridge_boot(void);
static int entries(void) { return screen == S_TITLE ? 4 : screen == S_MISSIONS ? mission_n : 5; }
static void go(int s)
{
    int i, medal; float t; const char *a, *b, *c;
    if (screen == S_TITLE) sel_title = sel;
    screen = s; sel = s == S_TITLE ? sel_title : 0;
    if (s == S_MISSIONS) for (i = 0; i < mission_n; i++) { ds_campaign_info(i, &a, &b, &c, &medal, &t); if (medal < 0) { sel = i; break; } }
}
static void key_up(void)   { sel = (sel + entries() - 1) % entries(); }
static void key_down(void) { sel = (sel + 1) % entries(); }
static void key_back(void) { if (screen != S_TITLE) go(S_TITLE); }
static void key_ok(HWND h)
{
    if (done) return;
    if (screen == S_TITLE) {
        if (sel == 3) PostMessageA(h, WM_CLOSE, 0, 0); else if (sel == 0 && ds_bridge_available()) { choice_bridge = 1; done = 1; }
        else go(sel == 0 ? S_MISSIONS : sel == 1 ? S_FREE : S_OPTIONS);
    } else if (screen == S_MISSIONS) { choice_mission = sel; done = 1; }
    else if (screen == S_FREE) { choice_free = sel; done = 1; }
    else {
        if (sel == 0) opt.software = !opt.software;
        else if (sel == 1) opt.fullscreen = xbox_FramebufferWindowFullscreen(1);
        else if (sel == 2) InterlockedExchange(&music_on, opt.music = !opt.music);
        else if (sel == 3) opt.tunes = !opt.tunes;
        else opt.voices = !opt.voices;
        options_save();
    }
}
static int pointer(HWND h, LPARAM l)            /* the entry under the mouse, -1 = none */
{
    RECT c; LONG cw, ch, w, ht; int x, y, i;
    GetClientRect(h, &c); cw = c.right; ch = c.bottom;
    if (cw <= 0 || ch <= 0) return -1;
    if ((long long)cw * H <= (long long)ch * W) { w = cw; ht = (LONG)((long long)cw * H / W); } else { ht = ch; w = (LONG)((long long)ch * W / H); }
    x = (int)(((short)LOWORD(l) - (cw - w) / 2) * (long long)W / w); y = (int)(((short)HIWORD(l) - (ch - ht) / 2) * (long long)H / ht);
    if (x < hit_x0 || x >= hit_x1 || y < hit_y || !hit_h) return -1;
    i = (y - hit_y) / hit_h;
    return i < hit_n ? i : -1;
}
/* From the window's procedure: 1 = the message was the menu's. */
static int menu_msg(HWND h, UINT m, WPARAM w, LPARAM l)
{
    int i;
    if (done) return m == WM_KEYDOWN || m == WM_LBUTTONDOWN || m == WM_LBUTTONUP;
    switch (m) {
    case WM_KEYDOWN:
        if (w == VK_UP || w == 'W') key_up();
        else if (w == VK_DOWN || w == 'S') key_down();
        else if (l & (1 << 30)) return 1;           /* the rest does not repeat */
        else if (w == VK_RETURN || w == VK_SPACE || w == 'Z') key_ok(h);
        else if (w == VK_ESCAPE || w == VK_BACK || w == 'X') key_back();
        else if ((screen == S_MISSIONS || screen == S_FREE) && w >= '1' && w < '1' + (WPARAM)entries()) { sel = (int)(w - '1'); key_ok(h); }
        return 1;
    case WM_MOUSEMOVE: if ((i = pointer(h, l)) >= 0) sel = i; return 1;
    case WM_LBUTTONDOWN: return 1;
    case WM_LBUTTONUP: if ((i = pointer(h, l)) >= 0) { sel = i; key_ok(h); } return 1;
    case WM_RBUTTONUP: key_back(); return 1;
    }
    return 0;
}
static void menu_pad(HWND h)
{
    static WORD last = 0xFFFF; static DWORD again; XINPUT_STATE st; WORD b, down; DWORD now = GetTickCount();
    if (xbox_HostPadGetState(0, &st) != ERROR_SUCCESS) { last = 0; return; }
    b = st.Gamepad.wButtons;
    if (st.Gamepad.sThumbLY > 16000) b |= XINPUT_GAMEPAD_DPAD_UP;
    if (st.Gamepad.sThumbLY < -16000) b |= XINPUT_GAMEPAD_DPAD_DOWN;
    down = (WORD)(b & ~last); last = b;
    if (down & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) again = now + 400;
    else if ((b & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN)) && (int)(now - again) >= 0) { down |= b & (XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN); again = now + 130; }
    if (down & XINPUT_GAMEPAD_DPAD_UP) key_up();
    if (down & XINPUT_GAMEPAD_DPAD_DOWN) key_down();
    if (down & (XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_START)) key_ok(h);
    if (down & XINPUT_GAMEPAD_B) key_back();
}

#define WHITE 0xF2F2F2
#define GREY  0xA8ACB0
/* The entry picked: its colour swings between yellow and red, and the emblem in
 * front of it turns about its upright axis, in the same colour. */
#define PULSE_T 1.5
#define SPIN_T  1.18
static unsigned pulse(void)
{
    double k = 0.5 + 0.5 * cos(GetTickCount() * (2 * 3.14159265 / 1000 / PULSE_T));
    return (unsigned)(206 + 18 * k) << 16 | (unsigned)(36 + 150 * k) << 8 | (unsigned)(22 + 74 * k);
}
static void mark(const sprite_t *s, float c, int cx, int cy, unsigned rgb, int alpha)
{
    float half; int x, y, i, r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    if (!s->px) return;
    half = s->w * 0.5f;
    for (y = 0; y < s->h; y++) for (x = -(int)(half * c) - 1; x <= (int)(half * c); x++) {
        int a = 0, l = 0;
        for (i = 0; i < 8; i++) {                   /* 8 samples across the pixel */
            int u = (int)floorf((x + (i + 0.5f) / 8) / c + half); uint32_t v; int va;
            if (u < 0 || u >= s->w) continue;
            v = s->px[y * s->w + u]; va = (int)(v >> 24);
            a += va; l += va * (int)((((v >> 16) & 255) * 77 + ((v >> 8) & 255) * 150 + (v & 255) * 29) >> 8);
        }
        if (!a) continue;
        l = l / a * 256 / 190; if (l > 256) l = 256; a /= 8;
        put(cx + x, cy - s->h / 2 + y, (unsigned)(r * l >> 8) << 16 | (unsigned)(g * l >> 8) << 8 | (unsigned)(b * l >> 8), (a + (a >> 7)) * alpha >> 8);
    }
}
static void spin(const sprite_t *s, int cx, int cy, unsigned rgb, int drop)
{
    float c = (float)fabs(cos(GetTickCount() * (2 * 3.14159265 / 1000 / SPIN_T)));
    if (c < 0.09f) c = 0.09f;                       /* seen from the side it keeps a little thickness */
    mark(s, c, cx + drop, cy + drop, 0, DROP_A);
    mark(s, c, cx, cy, rgb, 256);
}
static void bar(int x0, int x1, int y0, int y1)     /* a faint band behind it in the lists, fading to the right */
{
    int x, y;
    for (y = y0; y < y1; y++) for (x = x0; x < x1; x++) put(x, y, 0xFFFFFF, 44 * (x1 - x) / (x1 - x0));
}
static void hit(int x0, int x1, int y, int h, int n) { hit_x0 = x0; hit_x1 = x1; hit_y = y; hit_h = h; hit_n = n; }

/* ---- the title screen's pictures --------------------------------------------
 * In the middle of the wall, melting into it at the edges; each stays
 * SCENE_T seconds, drifting slowly closer, then the next one fades in. */
#define SX0 230
#define SX1 1050
#define SY1 660
#define SCENE_T 7.0f
static struct { int w, h; unsigned char *px; } scene[8]; static int scene_n; static unsigned short *scene_edge, *scene_light; static DWORD scene_t0;
/* The film takes the place of scene 0. The whole file stays in memory with the
 * place of each picture; a picture is unpacked when its turn comes. */
#define FILM_FPS 24
static struct { unsigned char *data; int *at; int n, shown; } film;     /* at: n + 1 places */
static int film_show(int k)
{
    int w, h, n; unsigned char *p;
    if (k == film.shown) return 1;
    film.shown = k;                                 /* a damaged picture: the one before it stays */
    if (!(p = stbi_load_from_memory(film.data + film.at[k], film.at[k + 1] - film.at[k], &w, &h, &n, 4))) return 0;
    if (w < 2 || h < 2) { stbi_image_free(p); return 0; }
    stbi_image_free(scene[0].px); scene[0].px = p; scene[0].w = w; scene[0].h = h;
    return 1;
}
static void film_free(void) { free(film.data); free(film.at); film.data = NULL; film.at = NULL; film.n = 0; }
static int film_load(void)
{
    FILE *f = fopen("menu\\video.mjpeg", "rb"); long len, i; int n = 0, room = 0, *q;
    if (!f) return 0;
    fseek(f, 0, SEEK_END); len = ftell(f); fseek(f, 0, SEEK_SET);
    if (len < 4 || len > 0x10000000 || !(film.data = malloc((size_t)len)) || fread(film.data, 1, (size_t)len, f) != (size_t)len) { fclose(f); film_free(); return 0; }
    fclose(f);
    for (i = 0; i + 2 < len; i++) {                 /* FF D8 FF starts a picture and is nowhere inside one */
        if (film.data[i] != 0xFF || film.data[i + 1] != 0xD8 || film.data[i + 2] != 0xFF) continue;
        if (n + 1 >= room) { if (!(q = realloc(film.at, (size_t)(room = room * 2 + 1024) * sizeof *q))) { film_free(); return 0; } film.at = q; }
        film.at[n++] = (int)i;
    }
    if (n) film.at[n] = (int)len;
    film.n = n; film.shown = -1;
    if (!n || !film_show(0)) { film_free(); return 0; }
    return 1;
}
static void scenes_load(void)
{
    int i, x, y, n; char nm[40];
    if (film_load()) { scene_n = 1; fprintf(stderr, "[MENU] film: %d pictures, %d x %d\n", film.n, scene[0].w, scene[0].h); }
    else for (i = 0; i < 8; i++) {
        sprintf(nm, "menu\\scene%d.png", i + 1);
        if ((scene[scene_n].px = stbi_load(nm, &scene[scene_n].w, &scene[scene_n].h, &n, 4)) != 0) scene_n++;
    }
    fprintf(stderr, "[MENU] scenes: %d\n", scene_n);
    if (!scene_n || !(scene_edge = malloc((SX1 - SX0) * SY1 * 2)) || !(scene_light = malloc((SX1 - SX0) * SY1 * 2))) { scene_n = 0; return; }
    for (y = 0; y < SY1; y++) for (x = 0; x < SX1 - SX0; x++) {     /* 0 to 256: how much of the picture shows */
        float a = x / 46.0f, b = (SX1 - SX0 - 1 - x) / 46.0f, c = (SY1 - 1 - y) / 190.0f;
        if (b < a) a = b; if (a > 1) a = 1; if (c > 1) c = 1;
        a = a * a * (3 - 2 * a); c = c * c * (3 - 2 * c);
        scene_edge[y * (SX1 - SX0) + x] = (unsigned short)(256 * a * c);
        a = 1.25f - x / 480.0f; b = 1.35f - y / 330.0f;             /* darker behind the entries */
        a = a < 0 ? 0 : a > 1 ? 1 : a; b = b < 0 ? 0 : b > 1 ? 1 : b;
        scene_light[y * (SX1 - SX0) + x] = (unsigned short)(256 * (0.88f - 0.50f * a * b));
    }
    scene_t0 = GetTickCount();
}
static void scene_draw(int k, float age, int alpha)
{
    float zoom = 1.0f + 0.006f * age, sw = (float)scene[k].w, sh = (float)scene[k].h, k1 = (SX1 - SX0) / sw, k2 = SY1 / sh, s; int x, y, w = scene[k].w, h = scene[k].h, st, u0, v0;
    s = (k1 > k2 ? k1 : k2) * zoom;                 /* fills the place; what is too much is cut */
    st = (int)(65536 / s); u0 = (int)((sw * 0.5f - (SX1 - SX0) * 0.5f / s) * 65536); v0 = (int)((sh * 0.5f - SY1 * 0.5f / s) * 65536);
    for (y = 0; y < SY1; y++) {
        int v = v0 + y * st, iv = v >> 16, fv = v >> 8 & 255; const unsigned char *r0, *r1; uint32_t *d = canvas + y * W + SX0;
        if (iv < 0) iv = 0, fv = 0; if (iv > h - 2) iv = h - 2;
        r0 = scene[k].px + (size_t)iv * w * 4; r1 = r0 + w * 4;
        for (x = 0; x < SX1 - SX0; x++) {
            int u = u0 + x * st, iu = u >> 16, fu = u >> 8 & 255, a = scene_edge[y * (SX1 - SX0) + x] * alpha >> 8, i, c[3]; const unsigned char *p, *q; uint32_t o = d[x];
            if (!a) continue;
            if (iu < 0) iu = 0, fu = 0; if (iu > w - 2) iu = w - 2;
            p = r0 + iu * 4; q = r1 + iu * 4;
            for (i = 0; i < 3; i++) c[i] = ((p[i] * (256 - fu) + p[i + 4] * fu) * (256 - fv) + (q[i] * (256 - fu) + q[i + 4] * fu) * fv) >> 16, c[i] = c[i] * scene_light[y * (SX1 - SX0) + x] >> 8;
            d[x] = (uint32_t)(((int)(o >> 16 & 255) * (256 - a) + c[0] * a) >> 8) << 16 | (uint32_t)(((int)(o >> 8 & 255) * (256 - a) + c[1] * a) >> 8) << 8 | (uint32_t)(((int)(o & 255) * (256 - a) + c[2] * a) >> 8);
        }
    }
}
static void scenes_draw(void)
{
    float t = (GetTickCount() - scene_t0) * 0.001f, in; int k;
    if (!scene_n) return;
    if (film.n) { film_show((int)((ULONGLONG)(GetTickCount() - scene_t0) * FILM_FPS / 1000 % film.n)); scene_draw(0, 0, 256); return; }
    k = (int)(t / SCENE_T); in = t - k * SCENE_T;
    if (scene_n > 1 && k > 0 && in < 1.2f) { scene_draw((k - 1) % scene_n, in + SCENE_T, 256); scene_draw(k % scene_n, in, (int)(256 * in / 1.2f)); }
    else scene_draw(k % scene_n, in, 256);
}

/* The emblem at the left end of the logo, as the mark in front of an entry. */
static sprite_t emblem(int w)
{
    sprite_t s = { 0 }; int x, y, i, j; float cx = logo_w * 0.0580f, cy = logo_h * 0.4804f, r = logo_w * 0.0434f, k = 2 * r / w;
    if (!logo || !(s.px = calloc((size_t)w * w, 4))) return s;
    s.w = s.h = w;
    for (y = 0; y < w; y++) for (x = 0; x < w; x++) {       /* 4 x 4 samples a pixel, inside the emblem's rim */
        unsigned c[3] = { 0 }, n = 0;
        for (j = 0; j < 4; j++) for (i = 0; i < 4; i++) {
            float dx = (x + (i + 0.5f) / 4) * k - r, dy = (y + (j + 0.5f) / 4) * k - r; int u = (int)(cx + dx), v = (int)(cy + dy); const unsigned char *q;
            if (dx * dx + dy * dy > r * r || u < 0 || v < 0 || u >= logo_w || v >= logo_h) continue;
            q = logo + (v * logo_w + u) * 4; c[0] += q[0]; c[1] += q[1]; c[2] += q[2]; n++;
        }
        if (n) s.px[y * w + x] = (n * 255 / 16) << 24 | (c[0] / n) << 16 | (c[1] / n) << 8 | (c[2] / n);
    }
    return s;
}
static sprite_t mark_on, mark_list, mark_off;

static void draw(const sprite_t *big, const sprite_t *small)
{
    static const char *const title[] = { "START", "FREE FLIGHT", "OPTIONS", "QUIT" };
    static const char *const medals[] = { "DONE", "BRONZE", "SILVER", "GOLD" };
    static const unsigned mcol[] = { GREY, 0xD08A4E, 0xD4DAE0, 0xF4C53A };
    int i, n = entries(), y; char s[96]; unsigned hot = pulse();
    memcpy(canvas, backdrop, W * H * 4);
    if (screen == S_TITLE) {
        scenes_draw();
        sprite(big, (W - big->w) / 2, 632);
        if (!big->w) text("STAR WARS  DARK SQUADRON", W / 2, 780, 2.2f, WHITE, 1);
        hit(250, 660, 56, 62, n);
        for (i = 0; i < n; i++) {
            y = 56 + 62 * i;
            if (i == sel) spin(&mark_on, 288, y + 31, hot, 10);
            else { mark(&mark_off, 1, 296, y + 39, 0, DROP_A); sprite(&mark_off, 288 - mark_off.w / 2, y + 31 - mark_off.h / 2); }
            entry(title[i], 326, y + 49, 1.4f, i == sel ? hot : 0xFFFFFF, 0);
        }
        return;
    }
    sprite(small, (W - small->w) / 2, 28);
    if (screen == S_MISSIONS) {
        text("OPERATION SANDSTORM", W / 2, 236, 1.25f, WHITE, 1);
        hit(70, 1210, 262, 66, n);
        shade(50, 254, 1230, 262 + 66 * n + 8, 0, 135);
        for (i = 0; i < n; i++) {
            const char *nm, *brief, *craft; int medal; float t; unsigned col = i == sel ? hot : GREY;
            ds_campaign_info(i, &nm, &brief, &craft, &medal, &t); y = 262 + 66 * i;
            if (i == sel) { bar(50, 1230, y + 4, y + 62); spin(&mark_list, 80, y + 33, hot, 7); }
            sprintf(s, "%d", i + 1); entry(s, 112, y + 45, 1.2f, col, 1);
            entry(nm, 150, y + 45, 1.2f, col, 0);
            entry(craft, 540, y + 44, 0.95f, col, 0);
            if (medal >= 0) {
                entry(medals[medal], 900, y + 44, 0.95f, mcol[medal], 0);
                sprintf(s, "%d:%02d", (int)t / 60, (int)t % 60); entry(s, 1180, y + 44, 0.95f, col, 2);
            }
        }
        { const char *nm, *brief, *craft; int medal; float t; ds_campaign_info(sel, &nm, &brief, &craft, &medal, &t); text(brief, W / 2, 844, 1.0f, WHITE, 1); }
    } else {
        int op = screen == S_OPTIONS;
        text(op ? "OPTIONS" : "FREE FLIGHT", W / 2, 266, 1.5f, WHITE, 1);
        hit(250, 1030, 330, 78, n);
        shade(230, 316, 1050, 330 + 78 * n + 14, 0, 135);
        for (i = 0; i < n; i++) {
            static const char *const on[] = { "Renderer", "Full screen", "Menu music", "Game music", "Radio voices" }; unsigned col = i == sel ? hot : GREY;
            y = 330 + 78 * i;
            if (i == sel) { bar(230, 1050, y + 6, y + 72); spin(&mark_list, 260, y + 39, hot, 8); }
            entry(op ? on[i] : free_name[i], 290, y + 53, 1.3f, col, 0);
            if (op) entry(i == 0 ? (opt.software ? "Software (slow)" : "Graphics card") : (i == 1 ? opt.fullscreen : i == 2 ? opt.music : i == 3 ? opt.tunes : opt.voices) ? "On" : "Off", 1000, y + 52, 1.1f, col, 2);
        }
        if (!op) text("Fly without missions or time limits", W / 2, 844, 1.0f, WHITE, 1);
    }
    text("Enter / A   Select          Esc / B   Back", W / 2, 920, 0.85f, GREY, 1);
}

static void show(HWND h, HDC dc, const BITMAPINFO *bi)
{
    static LONG lw, lh; RECT c; LONG cw, ch, w, ht;
    GetClientRect(h, &c); cw = c.right; ch = c.bottom;
    if (cw <= 0 || ch <= 0) return;
    if (cw != lw || ch != lh) { FillRect(dc, &c, (HBRUSH)GetStockObject(BLACK_BRUSH)); lw = cw; lh = ch; }
    if ((long long)cw * H <= (long long)ch * W) { w = cw; ht = (LONG)((long long)cw * H / W); } else { ht = ch; w = (LONG)((long long)ch * W / H); }
    SetStretchBltMode(dc, HALFTONE); SetBrushOrgEx(dc, 0, 0, NULL);
    StretchDIBits(dc, (cw - w) / 2, (ch - ht) / 2, w, ht, 0, 0, W, H, canvas, bi, DIB_RGB_COLORS, SRCCOPY);
}

/* On the window's thread, between the window's creation and the game's first picture. */
static void menu_run(HWND h, HDC dc)
{
    BITMAPINFO bi; sprite_t big, small; MSG msg; int n;
    if (!h) { SetEvent(ev_done); return; }
    canvas = malloc(W * H * 4); backdrop = malloc(W * H * 4);
    if (!canvas || !backdrop || !font_load()) {
        fprintf(stderr, "[MENU] the game's font could not be read from game\\data\\bootData.data: no menu\n"); fflush(stderr);
        SetEvent(ev_done); return;
    }
    SetWindowTextA(h, "Star Wars: Dark Squadron");
    memset(&bi, 0, sizeof bi); bi.bmiHeader.biSize = sizeof bi.bmiHeader; bi.bmiHeader.biWidth = W; bi.bmiHeader.biHeight = -H; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    backdrop_make();
    logo = stbi_load("menu\\logo.png", &logo_w, &logo_h, &n, 4);
    fprintf(stderr, "[MENU] logo: %s\n", logo ? "menu\\logo.png" : "none"); fflush(stderr);
    big = logo_scaled(860); small = logo_scaled(460); mark_on = emblem(52); mark_list = emblem(40); mark_off = emblem(30); scenes_load();
    music_on = opt.music;
    if (!getenv("RECOMP_MUTE")) music_thread = CreateThread(NULL, 0, music_run, NULL, 0, NULL);
    if (atoi(getenv("DS_MENU")) == 2) {             /* from a mission: its line in the list */
        const char *m = getenv("DS_MISSION"); int id = m ? atoi(m) : 0;
        go(S_MISSIONS); if (id >= 0 && id < mission_n) sel = id;
    }
    xbox_fb_premenu_msg = menu_msg;
    while (!done) {
        while (!done && PeekMessageA(&msg, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageA(&msg); }
        if (GetForegroundWindow() == h) menu_pad(h);
        draw(&big, &small); show(h, dc, &bi);
        Sleep(16);
    }
    InterlockedExchange(&music_stop, 1);
    if (music_thread) { WaitForSingleObject(music_thread, 3000); CloseHandle(music_thread); }
    n = xbox_FramebufferWindowFullscreen(0);        /* Alt+Enter may have changed it */
    if (n != opt.fullscreen) { opt.fullscreen = n; options_save(); }
    xbox_fb_premenu_msg = NULL;
    memset(canvas, 0, W * H * 4); show(h, dc, &bi);
    for (n = 0; n < scene_n; n++) stbi_image_free(scene[n].px);
    film_free();
    free(scene_edge); free(scene_light); free(mark_on.px); free(mark_list.px); free(mark_off.px);
    stbi_image_free(logo); free(big.px); free(small.px); free(atlas); free(backdrop); free(canvas);
    SetEvent(ev_done);
}

/* From main, before anything reads the choices: DS_MENU=1 shows the menu and
 * waits for a choice, DS_MENU=0 only applies the options, no DS_MENU leaves
 * everything as it is set. */
void ds_menu_boot(void)
{
    const char *e = getenv("DS_MENU"), *a, *b, *c; int m; float t; char buf[96]; FILE *f;
    if (!e || !*e) return;
    options_load();
    if (opt.fullscreen && !getenv("RECOMP_FULLSCREEN")) _putenv("RECOMP_FULLSCREEN=1");
    if (atoi(e) == 2 && ds_bridge_available()) choice_bridge = 1;       /* from a mission: straight to the bridge */
    else if (atoi(e) && getenv("RECOMP_FB_WINDOW")) {
        while (ds_campaign_info(mission_n, &a, &b, &c, &m, &t)) mission_n++;
        ev_done = CreateEventA(NULL, TRUE, FALSE, NULL);
        xbox_fb_premenu = menu_run;
        xbox_FramebufferWindowStart();
        WaitForSingleObject(ev_done, INFINITE);
        _putenv("RECOMP_LOADING_TEXT=");
        if (choice_bridge) {            /* on the first mission not completed yet, unless one was played */
            const char *was = getenv("DS_MISSION"); int i;
            if (!was || !*was) {
                for (i = 0; i < mission_n; i++) { ds_campaign_info(i, &a, &b, &c, &m, &t); if (m < 0) break; }
                snprintf(buf, sizeof buf, "DS_MISSION=%d", i < mission_n ? i : 0); _putenv(buf);
            }
        } else if (choice_free >= 0) {
            _putenv("DS_CAMPAIGN=0"); _putenv("DS_MISSION=");
            snprintf(buf, sizeof buf, "RECOMP_LOADING_TEXT=%s", free_name[choice_free]); _putenv(buf);
            if (free_level[choice_free][0]) { f = fopen("game\\startlvl.txt", "w"); if (f) { fprintf(f, "%s\n", free_level[choice_free]); fclose(f); } }
            else remove("game\\startlvl.txt");
        } else if (choice_mission >= 0) {
            _putenv("DS_CAMPAIGN=1");
            snprintf(buf, sizeof buf, "DS_MISSION=%d", choice_mission); _putenv(buf);
        }
        if (!choice_bridge) fprintf(stderr, "[MENU] chosen: %s %d, %s renderer\n", choice_free >= 0 ? "free flight" : "mission", (choice_free >= 0 ? choice_free : choice_mission) + 1, opt.software ? "software" : "OpenGL"); fflush(stderr);
    }
    if (choice_bridge) ds_bridge_boot();
    _putenv("DS_MENU=0");
    ds_voice_on = opt.voices; ds_game_music_on = opt.tunes;
    if (opt.software) _putenv("RECOMP_GL="); else _putenv("RECOMP_GL=1");
}
