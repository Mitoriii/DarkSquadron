/* DarkSquadronLauncher.exe: the window over the installer.
 *
 * It asks for the folders (the prototype, and the Trilogy build if the player
 * has it), checks them, runs Install.bat without a console, shows how far it
 * is, and starts the game. The installation itself is install/install.py; what
 * it prints with DS_INSTALL_PROGRESS=1 is read here ("step", "progress",
 * "wrong-input").
 *
 * Without a window, for another launcher or a script:
 *   DarkSquadronLauncher.exe --prepare --prototype=DIR [--trilogy=DIR] [--out=DIR]
 *   DarkSquadronLauncher.exe --play [--out=DIR]
 *
 * Dear ImGui on Win32 and OpenGL 1.1. The idea of a launcher drawn like the
 * game's own screens is Red Two's (github.com/gminustwo/red_two); no code of it
 * is used here. */
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <bcrypt.h>
#include <tlhelp32.h>
#include <GL/gl.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "imgui.h"
#include "imgui_impl_win32.h"
#include "imgui_impl_opengl2.h"
#define STBI_ONLY_PNG
#define STBI_NO_STDIO
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#pragma GCC diagnostic pop
#ifndef GL_CLAMP_TO_EDGE
#define GL_CLAMP_TO_EDGE 0x812F
#endif

typedef std::wstring W;
typedef std::string S;
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

/* ---- small things ---------------------------------------------------------- */
static S u8(const W &w)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), NULL, 0, NULL, NULL); S s(n, 0);
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), &s[0], n, NULL, NULL); return s;
}
static W wide(const S &s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), NULL, 0); W w(n, 0);
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), &w[0], n); return w;
}
static bool is_dir(const W &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && (a & FILE_ATTRIBUTE_DIRECTORY); }
static bool is_file(const W &p) { DWORD a = GetFileAttributesW(p.c_str()); return a != INVALID_FILE_ATTRIBUTES && !(a & FILE_ATTRIBUTE_DIRECTORY); }
static long long size_of(const W &p)
{
    WIN32_FILE_ATTRIBUTE_DATA a;
    return GetFileAttributesExW(p.c_str(), GetFileExInfoStandard, &a) ? ((long long)a.nFileSizeHigh << 32 | a.nFileSizeLow) : -1;
}
static W parent(const W &p) { size_t k = p.find_last_of(L"\\/"); return k == W::npos ? p : k == 2 ? p.substr(0, 3) : p.substr(0, k); }
static W join(const W &a, const W &b) { return !a.empty() && a.back() == L'\\' ? a + b : a + L"\\" + b; }
static W env(const wchar_t *n) { wchar_t b[2048]; DWORD k = GetEnvironmentVariableW(n, b, 2048); return k && k < 2048 ? W(b, k) : W(); }
static W tidy(W p)          /* a typed or pasted path: quotes, spaces, the last backslash */
{
    while (!p.empty() && (iswspace(p.back()) || p.back() == L'"')) p.pop_back();
    while (!p.empty() && (iswspace(p[0]) || p[0] == L'"')) p.erase(0, 1);
    for (wchar_t &c : p) if (c == L'/') c = L'\\';
    while (p.size() > 3 && p.back() == L'\\') p.pop_back();
    return p;
}
static bool same_path(const W &a, const W &b) { return _wcsicmp(a.c_str(), b.c_str()) == 0; }
static std::vector<W> folders_in(const W &d)
{
    std::vector<W> r; WIN32_FIND_DATAW f; HANDLE h = FindFirstFileW(join(d, L"*").c_str(), &f);
    if (h == INVALID_HANDLE_VALUE) return r;
    do if ((f.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) && !(f.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && f.cFileName[0] != L'.')
        r.push_back(join(d, f.cFileName));
    while (r.size() < 200 && FindNextFileW(h, &f));
    FindClose(h); return r;
}
static bool can_write(const W &d)
{
    W p = join(d, L".ds-write-test"); HANDLE h = CreateFileW(p.c_str(), GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_FLAG_DELETE_ON_CLOSE, NULL);
    if (h == INVALID_HANDLE_VALUE) return false;
    CloseHandle(h); return true;
}
static S sha256(const W &p)
{
    S out; BCRYPT_ALG_HANDLE a = NULL; BCRYPT_HASH_HANDLE h = NULL; std::vector<UCHAR> b(1 << 20); UCHAR d[32]; DWORD n;
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return out;
    if (!BCryptOpenAlgorithmProvider(&a, BCRYPT_SHA256_ALGORITHM, NULL, 0) && !BCryptCreateHash(a, &h, NULL, 0, NULL, 0, 0)) {
        while (ReadFile(f, b.data(), (DWORD)b.size(), &n, NULL) && n) BCryptHashData(h, b.data(), n, 0);
        if (!BCryptFinishHash(h, d, 32, 0)) for (UCHAR c : d) { char t[3]; snprintf(t, 3, "%02x", c); out += t; }
    }
    if (h) BCryptDestroyHash(h);
    if (a) BCryptCloseAlgorithmProvider(a, 0);
    CloseHandle(f); return out;
}

/* ---- the folders ------------------------------------------------------------ */
static W g_app, g_data;                 /* the launcher's folder; where it keeps what it makes */
enum { NONE, GOOD, BAD };
struct Place { char text[1024] = ""; W path; int state = NONE; S note; };
static Place g_proto, g_tril, g_out;
static bool g_out_chosen, g_installed, g_has_bridge;

static const char *XBE_SHA = "3541693faee94197c5e710bd29d185b56100666d7c2f7172daab25ec6645e269";   /* as in install.py */

static bool looks_prototype(const W &d) { return (is_file(join(d, L"darksquadron_prototype.xbe")) || is_file(join(d, L"default.xbe"))) && is_file(join(d, L"data\\lvlPack00.dat")); }
static bool looks_trilogy(const W &d)
{
    for (const W &k : { d, join(d, L"data") })
        if (is_file(join(k, L"bData.pool")) && is_file(join(k, L"lvlPack01.dat")) && is_file(join(k, L"lvlPack02.dat")) && is_file(join(k, L"lvlPack05.dat"))) return true;
    return false;
}
static void put(Place &f, const W &p) { f.path = tidy(p); S s = u8(f.path); snprintf(f.text, sizeof f.text, "%s", s.c_str()); }

static void check_out(void)
{
    if (!g_out_chosen) put(g_out, !g_data.empty() ? join(g_data, L"game") : g_proto.state == GOOD ? g_proto.path : W());
    g_installed = !g_out.path.empty() && is_file(join(g_out.path, L"DarkSquadron.exe")) && is_file(join(g_out.path, L"Launch.bat"));
    g_has_bridge = g_installed && is_file(join(g_out.path, L"menu\\bridge.pak"));
    g_out.state = NONE; g_out.note = "The game goes next to the prototype unless you choose another folder.";
    if (g_out.path.empty()) return;
    W d = g_out.path; while (!is_dir(d) && parent(d) != d) d = parent(d);
    if (d.size() < 3 || !is_dir(d)) { g_out.state = BAD; g_out.note = "This folder does not exist."; return; }
    if (!can_write(d)) { g_out.state = BAD; g_out.note = "Windows does not let programs write here. Choose another folder."; return; }
    g_out.state = GOOD;
    g_out.note = g_installed ? "The game is installed here." : same_path(g_out.path, g_proto.path) ? "Next to the prototype. Its own files are not changed." : "The game will be put here, with its own copy of the data.";
}
static void check_prototype(void)
{
    g_proto.path = tidy(wide(g_proto.text)); g_proto.state = NONE;
    g_proto.note = "Required. The folder that holds darksquadron_prototype.xbe and data.";
    if (!g_proto.path.empty()) {
        W p = g_proto.path;
        if (is_file(p)) p = parent(p);                                      /* the .xbe itself */
        if (!looks_prototype(p) && looks_prototype(parent(p))) p = parent(p);   /* its data folder */
        if (!looks_prototype(p)) for (const W &c : folders_in(p)) if (looks_prototype(c)) { p = c; break; }
        g_proto.state = BAD;
        if (!is_dir(p)) g_proto.note = "This folder does not exist.";
        else if (!looks_prototype(p)) g_proto.note = "No darksquadron_prototype.xbe with a data folder here.";
        else {
            W x = join(p, L"darksquadron_prototype.xbe"); if (!is_file(x)) x = join(p, L"default.xbe");
            put(g_proto, p);
            if (sha256(x) != XBE_SHA) g_proto.note = "Another version of the game. The prototype of 30 June 2004 is needed.";
            else { g_proto.state = GOOD; g_proto.note = "Dark Squadron prototype, 30 June 2004."; }
        }
    }
    check_out();
}
static void check_trilogy(void)
{
    g_tril.path = tidy(wide(g_tril.text)); g_tril.state = NONE;
    g_tril.note = g_has_bridge ? "Optional. The bridge stays, but mission 2 needs this folder for its soldiers." : "Optional. Without it: a list of the missions, and no soldiers in mission 2.";
    if (g_tril.path.empty()) return;
    W p = g_tril.path;
    if (is_file(p)) p = parent(p);
    g_tril.state = BAD;
    if (!is_dir(p)) { g_tril.note = "This folder does not exist."; return; }
    if (!looks_trilogy(p)) for (const W &c : folders_in(p)) if (looks_trilogy(c)) { p = c; break; }
    if (!looks_trilogy(p)) { g_tril.note = looks_prototype(p) ? "This is the prototype. The Trilogy build is another one." : "Not the Trilogy data: no bData.pool, lvlPack01, 02 and 05 here."; return; }
    put(g_tril, p);
    W k = is_file(join(p, L"bData.pool")) ? p : join(p, L"data");
    if (size_of(join(k, L"bData.pool")) != 72516448 || size_of(join(k, L"gTexPool.cData")) != 253889952) { g_tril.note = "Another version of the Trilogy build, or an incomplete copy."; return; }
    g_tril.state = GOOD; g_tril.note = "Trilogy build. It gives the Star Destroyer's bridge and mission 2's soldiers.";
}
static bool find_near(const W &d, int depth, bool (*looks)(const W &), W &found)
{
    if (looks(d)) { found = d; return true; }
    if (depth > 0) for (const W &c : folders_in(d)) {
        const wchar_t *n = wcsrchr(c.c_str(), L'\\') + 1;
        if (_wcsicmp(n, L"build") && _wcsicmp(n, L"game") && _wcsicmp(n, L"bridge") && find_near(c, depth - 1, looks, found)) return true;
    }
    return false;
}

static W ini(void) { return join(g_data.empty() ? g_app : g_data, L"launcher.ini"); }
static W ini_get(const wchar_t *k) { wchar_t b[1024]; GetPrivateProfileStringW(L"folders", k, L"", b, 1024, ini().c_str()); return b; }
static void save(void)
{
    if (!is_file(ini())) {              /* UTF-16, so that any folder name survives */
        HANDLE h = CreateFileW(ini().c_str(), GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL); DWORD n;
        if (h == INVALID_HANDLE_VALUE) return;
        WriteFile(h, "\xFF\xFE", 2, &n, NULL); CloseHandle(h);
    }
    WritePrivateProfileStringW(L"folders", L"prototype", g_proto.path.c_str(), ini().c_str());
    WritePrivateProfileStringW(L"folders", L"trilogy", g_tril.path.c_str(), ini().c_str());
    WritePrivateProfileStringW(L"folders", L"game", g_out_chosen ? g_out.path.c_str() : L"", ini().c_str());
}
static void load(void)
{
    W found;
    put(g_out, ini_get(L"game")); g_out_chosen = !g_out.path.empty();
    put(g_proto, ini_get(L"prototype"));
    if (g_proto.path.empty() && (find_near(g_app, 1, looks_prototype, found) || (parent(g_app).size() > 3 && find_near(parent(g_app), 1, looks_prototype, found)))) put(g_proto, found);
    check_prototype();
    put(g_tril, ini_get(L"trilogy"));
    if (g_tril.path.empty() && g_proto.state == GOOD && find_near(g_proto.path, 2, looks_trilogy, found)) put(g_tril, found);
    check_trilogy();
}
static S space_problem(void)
{
    ULARGE_INTEGER a; W w = g_data.empty() ? g_app : g_data; bool again = is_file(join(w, L"build\\mingw64\\.unpacked")); int need = again ? 1 : 4;
    if (GetDiskFreeSpaceExW(w.c_str(), &a, NULL, NULL) && a.QuadPart < (ULONGLONG)need << 30) {
        char t[160]; snprintf(t, sizeof t, "Not enough room: %d GB are needed on drive %s, %.1f GB are free.", need, u8(w.substr(0, 2)).c_str(), a.QuadPart / 1073741824.0); return t;
    }
    return "";
}

/* ---- the installation -------------------------------------------------------- */
static const char *STEPS[] = { "Check your files", "Get the tools", "Translate the prototype", "Compile the game", "Put the game in place" };
enum Screen { SETUP, RUNNING, DONE, FAILED, STARTING };
static Screen g_screen = SETUP;
static struct Run {
    std::mutex lock; std::thread reader; HANDLE process = NULL, job = NULL;
    std::vector<S> log; S text, wrong_id, wrong_why; int step = 0; float part = 0; DWORD t0 = 0, t1 = 0;
    std::atomic<bool> over{false}; DWORD code = 0; bool cancelled = false;
} g_run;
static S g_fail;

static void set_install_env(void)
{
    SetEnvironmentVariableW(L"DS_INSTALL_PROTOTYPE", g_proto.path.c_str());
    SetEnvironmentVariableW(L"DS_INSTALL_TRILOGY", g_tril.path.empty() ? NULL : g_tril.path.c_str());
    SetEnvironmentVariableW(L"DS_INSTALL_OUT", g_out.path.empty() ? NULL : g_out.path.c_str());
    SetEnvironmentVariableW(L"DS_INSTALL_WORK", g_data.empty() ? NULL : join(g_data, L"build").c_str());
    SetEnvironmentVariableW(L"DS_INSTALL_PROGRESS", L"1");
}
/* A batch file of `dir`, without a console window. The folders go through the
 * environment: nothing in a name can be taken for a command. The job ends all
 * the batch file started when it is closed. */
static HANDLE start_batch(const W &dir, const wchar_t *bat, HANDLE out, HANDLE *job)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; PROCESS_INFORMATION pi; STARTUPINFOW si; memset(&si, 0, sizeof si); si.cb = sizeof si;
    HANDLE nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0, NULL);
    HANDLE in, end; CreatePipe(&in, &end, &sa, 0); CloseHandle(end);          /* an input that is at its end: nothing can wait for a key */
    W shell = env(L"ComSpec"); if (shell.empty()) shell = L"C:\\Windows\\System32\\cmd.exe";
    W cmd = L"\"" + shell + L"\" /d /c " + bat;
    si.dwFlags = STARTF_USESTDHANDLES; si.hStdInput = in; si.hStdOutput = si.hStdError = out ? out : nul;
    BOOL ok = CreateProcessW(shell.c_str(), &cmd[0], NULL, NULL, TRUE, CREATE_NO_WINDOW | (job ? CREATE_SUSPENDED : 0), NULL, dir.c_str(), &si, &pi);
    CloseHandle(nul); CloseHandle(in);
    if (!ok) return NULL;
    if (job) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION l; memset(&l, 0, sizeof l); l.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        *job = CreateJobObjectW(NULL, NULL); SetInformationJobObject(*job, JobObjectExtendedLimitInformation, &l, sizeof l);
        AssignProcessToJobObject(*job, pi.hProcess); ResumeThread(pi.hThread);
    }
    CloseHandle(pi.hThread); return pi.hProcess;
}
static void take_line(S s)
{
    while (!s.empty() && (s.back() == '\r' || s.back() == ' ')) s.pop_back();
    std::lock_guard<std::mutex> g(g_run.lock);
    int n; float p; int k = 0;
    if (sscanf(s.c_str(), "step %d", &n) == 1 && s.size() < 8) { g_run.step = n - 1; return; }
    if (sscanf(s.c_str(), "progress %f %n", &p, &k) == 1) { g_run.part = p; g_run.text = s.substr(k ? k : s.size()); return; }
    if (!s.compare(0, 12, "wrong-input ")) { size_t e = s.find(' ', 12); if (e != S::npos) { g_run.wrong_id = s.substr(12, e - 12); g_run.wrong_why = s.substr(e + 1); } return; }
    if (s.empty() && (g_run.log.empty() || g_run.log.back().empty())) return;
    g_run.log.push_back(s);
}
static void begin(void)
{
    SECURITY_ATTRIBUTES sa = { sizeof sa, NULL, TRUE }; HANDLE r, w;
    save(); set_install_env();
    if (g_run.reader.joinable()) g_run.reader.join();
    g_run.log.clear(); g_run.text = "Getting ready (the first time, Python is downloaded: 40 MB)"; g_run.wrong_id = g_run.wrong_why = ""; g_run.step = 0; g_run.part = 0;
    g_run.over = false; g_run.cancelled = false; g_run.t0 = GetTickCount(); g_fail = ""; g_screen = RUNNING;
    CreatePipe(&r, &w, &sa, 0); SetHandleInformation(r, HANDLE_FLAG_INHERIT, 0);
    g_run.process = start_batch(g_app, L"Install.bat", w, &g_run.job);
    CloseHandle(w);
    if (!g_run.process) { CloseHandle(r); g_fail = "Windows could not start Install.bat."; g_screen = FAILED; return; }
    SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED);            /* no sleep in the middle */
    g_run.reader = std::thread([r] {
        char b[4096]; DWORD n; S line; FILE *f = _wfopen(join(g_data.empty() ? g_app : g_data, L"install-log.txt").c_str(), L"wb");
        while (ReadFile(r, b, sizeof b, &n, NULL) && n) {
            if (f) { fwrite(b, 1, n, f); fflush(f); }
            for (DWORD i = 0; i < n; i++) if (b[i] == '\n') { take_line(line); line.clear(); } else line += b[i];
        }
        if (!line.empty()) take_line(line);
        if (f) fclose(f);
        CloseHandle(r); WaitForSingleObject(g_run.process, INFINITE); GetExitCodeProcess(g_run.process, &g_run.code);
        g_run.t1 = GetTickCount(); g_run.over = true;
    });
}
static void cancel(void) { g_run.cancelled = true; if (g_run.job) TerminateJobObject(g_run.job, 1); }
static void finish(HWND wnd)            /* the installer has ended */
{
    g_run.reader.join(); CloseHandle(g_run.process); CloseHandle(g_run.job); g_run.process = g_run.job = NULL;
    SetThreadExecutionState(ES_CONTINUOUS); check_out(); check_trilogy();
    if (g_run.cancelled) { g_screen = SETUP; return; }
    if (g_run.code == 0 && g_installed) g_screen = DONE;
    else if (g_run.wrong_id == "prototype") { g_proto.state = BAD; g_proto.note = g_run.wrong_why; g_screen = SETUP; }
    else if (g_run.wrong_id == "trilogy") { g_tril.state = BAD; g_tril.note = g_run.wrong_why; g_screen = SETUP; }
    else {
        size_t i = g_run.log.size(), a = i; int n = 0;
        while (i--) if (!g_run.log[i].compare(0, 9, "STOPPED: ")) { a = i; break; }
        if (a == g_run.log.size()) a = a > 6 ? a - 6 : 0;
        for (i = a; i < g_run.log.size() && n < 9; i++) if (!g_run.log[i].empty() && g_run.log[i].find("The installation did not finish") != 0) {
            g_fail += (n++ ? "\n" : "") + (g_run.log[i].compare(0, 9, "STOPPED: ") ? g_run.log[i] : g_run.log[i].substr(9)); }
        if (g_fail.empty()) g_fail = "The installer ended without saying why.";
        g_screen = FAILED;
    }
    FLASHWINFO f = { sizeof f, wnd, FLASHW_ALL | FLASHW_TIMERNOFG, 3, 0 }; FlashWindowEx(&f);
}

/* ---- the game ---------------------------------------------------------------- */
static HANDLE g_game; static DWORD g_game_t0, g_seen_at;
static bool game_running(void)
{
    PROCESSENTRY32W e; e.dwSize = sizeof e; bool yes = false; HANDLE h = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (Process32FirstW(h, &e)) do if (!_wcsicmp(e.szExeFile, L"DarkSquadron.exe")) yes = true; while (!yes && Process32NextW(h, &e));
    CloseHandle(h); return yes;
}
static void play(void)
{
    save(); g_game = start_batch(g_out.path, L"Launch.bat", NULL, NULL); g_game_t0 = GetTickCount(); g_seen_at = 0; g_screen = STARTING;
    if (!g_game) { g_fail = "Windows could not start Launch.bat."; g_screen = FAILED; }
}
/* true: the game is up, the launcher can go */
static bool starting(void)
{
    static DWORD last; DWORD now = GetTickCount();
    if (now - last < 300) return false;
    last = now;
    if (!g_seen_at && game_running()) g_seen_at = now;
    if (WaitForSingleObject(g_game, 0) == WAIT_OBJECT_0 && !game_running()) {
        CloseHandle(g_game); g_game = NULL; g_screen = FAILED;
        g_fail = "The game stopped as soon as it started.\nlog.txt, in the game's folder, says more: please send it with your report.";
        return false;
    }
    return g_seen_at && now - g_seen_at > 2500;
}

/* ---- drawing ------------------------------------------------------------------ */
static const ImU32 RED = IM_COL32(208, 24, 28, 255), SILVER = IM_COL32(214, 212, 208, 255), TEXT = IM_COL32(226, 226, 226, 255),
    DIM = IM_COL32(146, 148, 154, 255), GREEN = IM_COL32(110, 214, 120, 255), AMBER = IM_COL32(255, 170, 60, 255), INK = IM_COL32(14, 14, 16, 255);
static ImFont *g_med, *g_bold; static GLuint g_logo; static int g_lw, g_lh;
static float U; static ImVec2 O;        /* the page is 1120 x 700 units, U pixels each, from O */
static ImDrawList *D;
static ImU32 fade(ImU32 c, float a) { return (c & 0x00FFFFFF) | (ImU32)((c >> 24) * a) << 24; }
static ImVec2 at(float x, float y) { return ImVec2(O.x + x * U, O.y + y * U); }
static float width(ImFont *f, float px, const char *s) { return f->CalcTextSizeA(px * U, FLT_MAX, 0, s).x / U; }
static void text(ImFont *f, float px, float x, float y, ImU32 c, const char *s, float wrap = 0, const char *end = NULL) { D->AddText(f, px * U, at(x, y), c, s, end, wrap * U); }
static void centred(ImFont *f, float px, float x, float y, ImU32 c, const char *s) { text(f, px, x - width(f, px, s) / 2, y, c, s); }
static void rect(float x, float y, float w, float h, ImU32 c, float r = 0) { D->AddRectFilled(at(x, y), at(x + w, y + h), c, r * U); }
static void frame(float x, float y, float w, float h, ImU32 c, float t, float r = 0) { D->AddRect(at(x, y), at(x + w, y + h), c, r * U, 0, t * U); }
static void tick(float x, float y, ImU32 c, float k = 1)
{
    ImVec2 p[3] = { at(x - 5 * k, y), at(x - 1.5f * k, y + 4 * k), at(x + 6 * k, y - 5 * k) }; D->AddPolyline(p, 3, c, 0, 2.4f * k * U);
}
static void cross(float x, float y, ImU32 c) { D->AddLine(at(x - 4, y - 4), at(x + 4, y + 4), c, 2.2f * U); D->AddLine(at(x - 4, y + 4), at(x + 4, y - 4), c, 2.2f * U); }

/* style 0 quiet, 1 the one to press */
static bool button(const char *id, const char *label, float x, float y, float w, float h, int style, bool on = true)
{
    ImGui::SetCursorScreenPos(at(x, y)); ImGui::BeginDisabled(!on);
    bool hit = ImGui::InvisibleButton(id, ImVec2(w * U, h * U), ImGuiButtonFlags_EnableNav);
    bool hot = on && (ImGui::IsItemHovered() || (ImGui::IsItemFocused() && ImGui::GetIO().NavVisible)), down = ImGui::IsItemActive();
    ImGui::EndDisabled();
    if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
    float a = on ? 1.f : 0.35f;
    if (style) {
        D->AddRectFilledMultiColor(at(x, y), at(x + w, y + h), fade(hot ? IM_COL32(236, 40, 40, 255) : IM_COL32(196, 22, 26, 255), a), fade(hot ? IM_COL32(236, 40, 40, 255) : IM_COL32(196, 22, 26, 255), a),
                                   fade(down ? IM_COL32(90, 6, 8, 255) : IM_COL32(128, 10, 14, 255), a), fade(down ? IM_COL32(90, 6, 8, 255) : IM_COL32(128, 10, 14, 255), a));
        frame(x, y, w, h, fade(hot ? SILVER : IM_COL32(255, 96, 90, 255), a * (hot ? 1 : 0.6f)), 1.4f);
    } else {
        rect(x, y, w, h, fade(hot ? IM_COL32(58, 60, 66, 255) : IM_COL32(32, 34, 38, 255), a), 0);
        frame(x, y, w, h, fade(hot ? SILVER : IM_COL32(120, 122, 128, 255), a * (hot ? 1 : 0.7f)), 1.2f);
    }
    float px = style ? 25 : 18;
    centred(g_bold, px, x + w / 2, y + h / 2 - px * 0.52f + (down ? 1 : 0), fade(style || hot ? IM_COL32_WHITE : SILVER, a), label);
    return hit && on;
}
static W pick(HWND wnd, const wchar_t *title, const W &from)
{
    IFileOpenDialog *d = NULL; IShellItem *it = NULL; PWSTR s = NULL; W r; DWORD o;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER, IID_IFileOpenDialog, (void **)&d))) return r;
    d->GetOptions(&o); d->SetOptions(o | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST); d->SetTitle(title);
    if (!from.empty() && SUCCEEDED(SHCreateItemFromParsingName(from.c_str(), NULL, IID_IShellItem, (void **)&it))) { d->SetFolder(it); it->Release(); it = NULL; }
    if (SUCCEEDED(d->Show(wnd)) && SUCCEEDED(d->GetResult(&it))) { if (SUCCEEDED(it->GetDisplayName(SIGDN_FILESYSPATH, &s))) { r = s; CoTaskMemFree(s); } it->Release(); }
    d->Release(); return r;
}
/* one folder: title, box, BROWSE, what the check found. true: changed */
static bool row(HWND wnd, const char *id, const char *title, const char *tag, const wchar_t *ask, Place &f, float y)
{
    bool changed = false; const float x = 110, w = 900;
    ImU32 lamp = f.state == GOOD ? GREEN : f.state == BAD ? RED : IM_COL32(90, 92, 98, 255);
    rect(x, y, w, 100, IM_COL32(18, 19, 22, 225)); rect(x, y, 4, 100, lamp);
    text(g_bold, 22, x + 22, y + 9, SILVER, title);
    text(g_med, 16, x + 32 + width(g_bold, 22, title), y + 14, DIM, tag);
    ImGui::PushID(id); ImGui::SetCursorScreenPos(at(x + 22, y + 38)); ImGui::SetNextItemWidth((w - 172) * U);
    ImGui::PushFont(g_med, 18 * U);
    ImGui::InputTextWithHint("##path", "Browse, or drop the folder on this window", f.text, sizeof f.text);
    if (ImGui::IsItemDeactivatedAfterEdit()) changed = true;
    ImGui::PopFont();
    if (button("browse", "BROWSE", x + w - 134, y + 38, 112, 30, 0)) { W p = pick(wnd, ask, f.path); if (!p.empty()) { put(f, p); changed = true; } }
    ImGui::PopID();
    if (f.state == GOOD) tick(x + 29, y + 84, GREEN, 0.9f); else if (f.state == BAD) cross(x + 29, y + 84, IM_COL32(255, 90, 84, 255));
    text(g_med, 16.5f, x + (f.state == NONE ? 22 : 44), y + 74, f.state == GOOD ? GREEN : f.state == BAD ? IM_COL32(255, 120, 112, 255) : DIM, f.note.c_str());
    return changed;
}
static void heading(const char *s, const char *right)
{
    text(g_bold, 20, 110, 152, RED, s); text(g_med, 17, 1010 - width(g_med, 17, right), 154, DIM, right);
    D->AddLine(at(110, 180), at(1010, 180), fade(RED, 0.55f), 1.2f * U);
}
static bool g_details, g_confirm; static S g_problem;

static void setup_page(HWND wnd)
{
    heading(g_installed ? "READY FOR LAUNCH" : "INSTALLATION", g_installed ? "Operation Sandstorm" : "About 20 minutes, 4 GB, Internet needed the first time");
    if (!is_file(join(g_app, L"install\\install.py")) || !is_file(join(g_app, L"Install.bat"))) {
        text(g_med, 22, 110, 220, TEXT, "The installer's files are not next to this program. Unpack the whole archive into a folder, then start DarkSquadronLauncher.exe from there.", 900); return; }
    if (row(wnd, "p", "Dark Squadron prototype", "required", L"The folder of the Dark Squadron prototype", g_proto, 194)) { check_prototype(); check_trilogy(); g_problem = ""; }
    if (row(wnd, "t", "Trilogy build", "optional: the bridge, the soldiers", L"The folder of the Trilogy build", g_tril, 304)) { check_trilogy(); g_problem = ""; }
    if (row(wnd, "o", "Where to put the game", "", L"Where to put the game", g_out, 414)) {
        W p = tidy(wide(g_out.text)); g_out_chosen = !p.empty() && !same_path(p, g_proto.path); put(g_out, p); check_out(); check_trilogy(); g_problem = ""; }
    bool ok = g_proto.state == GOOD && g_tril.state != BAD && g_out.state == GOOD;
    bool go;
    if (g_installed) {
        go = button("install", "INSTALL AGAIN", 110, 536, 200, 54, 0, ok);
        if (button("open", "OPEN FOLDER", 324, 536, 200, 54, 0)) ShellExecuteW(wnd, L"open", g_out.path.c_str(), NULL, NULL, SW_SHOWNORMAL);
        if (button("play", "PLAY", 730, 536, 280, 54, 1)) { play(); return; }
    } else go = button("install", "INSTALL", 730, 536, 280, 54, 1, ok);
    if (go) {
        g_problem = space_problem();
        if (g_problem.empty() && !can_write(g_data.empty() ? g_app : g_data)) g_problem = "This program's own folder cannot be written to. Move it out of Program Files or the archive.";
        if (g_problem.empty() && game_running()) g_problem = "The game is running. Close it first.";
        if (g_problem.empty()) begin();
    }
    if (!g_problem.empty()) text(g_med, 18, 110, 602, IM_COL32(255, 120, 112, 255), g_problem.c_str(), 900);
    else if (g_installed) text(g_med, 17, 110, 602, DIM, "Install again after downloading a new version, or to add the bridge. Your progress is kept.");
    else text(g_med, 17, 110, 602, DIM, "No game file is downloaded. Everything is made on this PC from your own copy.");
}
static void log_box(float x, float y, float w, float h)
{
    rect(x, y, w, h, IM_COL32(8, 8, 10, 235)); frame(x, y, w, h, IM_COL32(80, 82, 88, 255), 1);
    ImGui::SetCursorScreenPos(at(x + 12, y + 8)); ImGui::BeginChild("log", ImVec2((w - 18) * U, (h - 16) * U));
    ImGui::PushFont(g_med, 16 * U); std::lock_guard<std::mutex> g(g_run.lock);
    size_t n = g_run.log.size(); ImGui::PushTextWrapPos(0);
    for (size_t i = n > 400 ? n - 400 : 0; i < n; i++) ImGui::TextUnformatted(g_run.log[i].c_str());
    ImGui::PopTextWrapPos(); if (ImGui::GetScrollY() >= ImGui::GetScrollMaxY() - 30 * U) ImGui::SetScrollHereY(1);
    ImGui::PopFont(); ImGui::EndChild();
}
static void running_page(float t)
{
    int step; float part; S what; char b[64]; static float shown; DWORD s = (GetTickCount() - g_run.t0) / 1000;
    { std::lock_guard<std::mutex> g(g_run.lock); step = g_run.step; part = g_run.part; what = g_run.text; }
    if (part < shown - 0.2f || s < 1) shown = part;
    shown += (part - shown) * std::min(1.f, ImGui::GetIO().DeltaTime * 4);
    snprintf(b, sizeof b, "%u:%02u elapsed", (unsigned)s / 60, (unsigned)s % 60); heading("INSTALLING", b);
    if (g_details) log_box(110, 200, 900, 236);
    else for (int i = 0; i < 5; i++) {
        float y = 212 + i * 44.f; bool done = i < step, now = i == step;
        if (now) rect(110, y - 7, 900, 38, IM_COL32(60, 10, 12, (int)(120 + 40 * sinf(t * 3))));
        D->AddCircle(at(134, y + 12), 11 * U, done ? GREEN : now ? RED : IM_COL32(90, 92, 98, 255), 28, 1.6f * U);
        if (done) tick(133.5f, y + 12.5f, GREEN, 0.9f);
        else if (now) { D->PathArcTo(at(134, y + 12), 6 * U, t * 4, t * 4 + 4.2f, 20); D->PathStroke(SILVER, 0, 2.2f * U); }
        text(now ? g_bold : g_med, 23, 162, y, done ? TEXT : now ? IM_COL32_WHITE : DIM, STEPS[i]);
    }
    rect(110, 462, 900, 16, IM_COL32(26, 27, 30, 255));
    D->AddRectFilledMultiColor(at(110, 462), at(110 + 900 * shown, 478), IM_COL32(120, 10, 14, 255), IM_COL32(240, 44, 40, 255), IM_COL32(240, 44, 40, 255), IM_COL32(120, 10, 14, 255));
    for (int i = 1; i < 60; i++) D->AddLine(at(110 + i * 15.f, 462), at(110 + i * 15.f, 478), IM_COL32(0, 0, 0, 120), 1.5f * U);
    frame(110, 462, 900, 16, IM_COL32(120, 122, 128, 200), 1);
    text(g_med, 18, 110, 486, TEXT, what.c_str(), 760); snprintf(b, sizeof b, "%d%%", (int)(shown * 100)); text(g_bold, 22, 1010 - width(g_bold, 22, b), 484, SILVER, b);
    if (button("details", g_details ? "HIDE DETAILS" : "DETAILS", 110, 536, 200, 54, 0)) g_details = !g_details;
    if (button("cancel", "CANCEL", 810, 536, 200, 54, 0)) g_confirm = true;
    text(g_med, 17, 110, 602, DIM, "You can use the PC meanwhile. What is already done is kept if you stop.");
}
static void confirm_box(void)
{
    if (!g_confirm) return;
    if (g_screen != RUNNING) { g_confirm = false; return; }
    static int was = -1; int now = ImGui::GetFrameCount();
    ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    if (now != was + 1) ImGui::SetNextWindowFocus();        /* just opened: over the page, and over the log in it */
    was = now;
    ImGui::Begin("confirm", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground);
    D = ImGui::GetWindowDrawList(); D->AddRectFilled(ImVec2(0, 0), ImGui::GetIO().DisplaySize, IM_COL32(0, 0, 0, 170));
    rect(330, 250, 460, 180, IM_COL32(20, 21, 24, 255)); frame(330, 250, 460, 180, RED, 1.6f);
    centred(g_bold, 25, 560, 272, IM_COL32_WHITE, "Stop the installation?"); centred(g_med, 18, 560, 308, DIM, "It will go on from what is already done next time.");
    if (button("stop", "STOP", 354, 360, 196, 46, 0)) { cancel(); g_confirm = false; }
    if (button("goon", "GO ON", 570, 360, 196, 46, 1)) g_confirm = false;
    ImGui::End();
}
static void done_page(HWND wnd)
{
    char b[80]; DWORD s = (g_run.t1 - g_run.t0) / 1000; snprintf(b, sizeof b, "%u:%02u", (unsigned)s / 60, (unsigned)s % 60);
    heading("INSTALLED", b); centred(g_bold, 44, 560, 236, SILVER, "READY FOR LAUNCH");
    centred(g_med, 21, 560, 296, TEXT, g_has_bridge ? "START opens the Star Destroyer's bridge, where you choose a mission." : "START opens the list of the seven missions.");
    centred(g_med, 18, 560, 328, DIM, u8(g_out.path).c_str());
    if (button("play", "PLAY", 400, 388, 320, 64, 1)) { play(); return; }
    if (button("open", "OPEN FOLDER", 110, 536, 200, 54, 0)) ShellExecuteW(wnd, L"open", g_out.path.c_str(), NULL, NULL, SW_SHOWNORMAL);
    if (button("back", "BACK", 810, 536, 200, 54, 0)) g_screen = SETUP;
    text(g_med, 17, 110, 602, DIM, "The \"build\" folder next to this program (about 3 GB) makes updates quicker. You can delete it.");
}
static void failed_page(HWND wnd)
{
    heading("STOPPED", "");
    if (g_details) log_box(110, 200, 900, 316);
    else text(g_med, 20, 110, 206, TEXT, g_fail.c_str(), 900);
    if (button("back", "BACK", 110, 536, 160, 54, 0)) { g_screen = SETUP; g_details = false; }
    if (button("details", g_details ? "HIDE DETAILS" : "DETAILS", 284, 536, 200, 54, 0)) g_details = !g_details;
    if (button("copy", "COPY", 498, 536, 160, 54, 0)) {
        std::lock_guard<std::mutex> g(g_run.lock); S all = g_fail + "\n\n"; size_t n = g_run.log.size();
        for (size_t i = n > 200 ? n - 200 : 0; i < n; i++) all += g_run.log[i] + "\n";
        ImGui::SetClipboardText(all.c_str()); }
    if (button("again", "TRY AGAIN", 730, 536, 280, 54, 1, g_proto.state == GOOD)) { g_details = false; if (g_game_t0 && g_installed && g_run.code == 0) play(); else begin(); }
}
static void starting_page(float t)
{
    heading("LAUNCH", ""); centred(g_bold, 38, 560, 270, SILVER, "STARTING THE GAME");
    centred(g_med, 20, 560, 324, DIM, is_file(join(g_out.path, L"game\\default.xbe")) ? "One moment..." : "Making the game folder, once only (480 MB)...");
    D->PathArcTo(at(560, 400), 22 * U, t * 4, t * 4 + 4.4f, 32); D->PathStroke(RED, 0, 4 * U);
}
static void backdrop(float t)
{
    ImVec2 d = ImGui::GetIO().DisplaySize; D = ImGui::GetBackgroundDrawList(); static float st[260][3]; static bool made;
    if (!made) { made = true; unsigned r = 1977; for (auto &s : st) for (float &v : s) { r = r * 1103515245u + 12345u; v = ((r >> 16) & 0x7fff) / 32768.f; } }
    D->AddRectFilledMultiColor(ImVec2(0, 0), d, IM_COL32(5, 5, 8, 255), IM_COL32(5, 5, 8, 255), IM_COL32(26, 6, 9, 255), IM_COL32(26, 6, 9, 255));
    for (auto &s : st) {
        float x = fmodf(s[0] + t * 0.0016f * (0.4f + s[2]), 1.f) * d.x, k = (0.35f + 0.65f * s[2]) * (0.8f + 0.2f * sinf(t * (1 + s[1]) + s[0] * 40));
        D->AddCircleFilled(ImVec2(x, s[1] * d.y), (0.5f + s[2]) * U, IM_COL32(220, 226, 240, (int)(k * 190)), 8);
    }
}
static void page(HWND wnd)
{
    ImGuiIO &io = ImGui::GetIO(); float t = (float)ImGui::GetTime();
    U = std::max(0.3f, std::min(io.DisplaySize.x / 1120, io.DisplaySize.y / 700)); O = ImVec2((io.DisplaySize.x - 1120 * U) / 2, (io.DisplaySize.y - 700 * U) / 2);
    backdrop(t);
    ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(io.DisplaySize);
    ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(10 * U, 6 * U)); ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 12 * U);
    ImGui::Begin("page", NULL, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus);
    D = ImGui::GetWindowDrawList();
    rect(70, 126, 980, 524, IM_COL32(10, 10, 12, 200)); frame(70, 126, 980, 524, IM_COL32(96, 98, 104, 255), 1.2f, 10); frame(75, 131, 970, 514, RED, 1.6f, 7);
    if (g_logo) { float w = 560, h = w * g_lh / g_lw; D->AddImage((ImTextureID)(intptr_t)g_logo, at(560 - w / 2, 64 - h / 2 + 2), at(560 + w / 2, 64 + h / 2 + 2)); }
    bool asked = g_confirm; ImGui::BeginDisabled(asked);
    switch (g_screen) {
    case SETUP: setup_page(wnd); break;
    case RUNNING: running_page(t); break;
    case DONE: done_page(wnd); break;
    case FAILED: failed_page(wnd); break;
    case STARTING: starting_page(t); break;
    }
    ImGui::EndDisabled();
    D = ImGui::GetWindowDrawList(); centred(g_med, 14.5f, 560, 664, IM_COL32(104, 106, 112, 255), "A fan preservation project, not affiliated with Lucasfilm, Disney or Factor 5.");
    ImGui::End(); confirm_box(); ImGui::PopStyleVar(2);
}

/* ---- the window ----------------------------------------------------------------- */
static std::vector<W> g_dropped;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l)
{
    if (ImGui_ImplWin32_WndProcHandler(h, m, w, l)) return 1;
    switch (m) {
    case WM_SIZE: if (w != SIZE_MINIMIZED) glViewport(0, 0, LOWORD(l), HIWORD(l)); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)l)->ptMinTrackSize = POINT{ 720, 480 }; return 0;
    case WM_DPICHANGED: { RECT *r = (RECT *)l; SetWindowPos(h, NULL, r->left, r->top, r->right - r->left, r->bottom - r->top, SWP_NOZORDER | SWP_NOACTIVATE); return 0; }
    case WM_DROPFILES: { HDROP d = (HDROP)w; UINT n = DragQueryFileW(d, 0xFFFFFFFF, NULL, 0); wchar_t b[1024]; for (UINT i = 0; i < n && i < 8; i++) if (DragQueryFileW(d, i, b, 1024)) g_dropped.push_back(b); DragFinish(d); return 0; }
    case WM_SYSCOMMAND: if ((w & 0xfff0) == SC_KEYMENU) return 0; break;
    case WM_CLOSE: if (g_screen == RUNNING) { g_confirm = true; SetForegroundWindow(h); return 0; } DestroyWindow(h); return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
static void dropped(void)               /* the folder says itself which one it is */
{
    for (const W &p : g_dropped) if (g_screen == SETUP) {
        W d = is_file(p) ? parent(p) : p, f;
        if (find_near(d, 1, looks_trilogy, f) && !looks_prototype(d)) { put(g_tril, f); check_trilogy(); }
        else { put(g_proto, p); check_prototype(); check_trilogy(); }
        g_problem = "";
    }
    g_dropped.clear();
}
static void *resource(const wchar_t *n, int *size) { HRSRC r = FindResourceW(NULL, n, RT_RCDATA); *size = (int)SizeofResource(NULL, r); return LockResource(LoadResource(NULL, r)); }
static void load_logo(void)
{
    int n, c, lv = 0; unsigned char *raw = (unsigned char *)resource(L"LOGO", &n), *p = stbi_load_from_memory(raw, n, &g_lw, &g_lh, &c, 4);
    if (!p) return;
    int w = g_lw & ~1, h = g_lh & ~1; std::vector<unsigned char> a((size_t)w * h * 4), b;
    for (int y = 0; y < h; y++) memcpy(&a[(size_t)y * w * 4], p + (size_t)y * g_lw * 4, (size_t)w * 4);
    stbi_image_free(p); g_lw = w; g_lh = h;
    glGenTextures(1, &g_logo); glBindTexture(GL_TEXTURE_2D, g_logo); glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR_MIPMAP_LINEAR); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE); glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    for (;;) {                          /* the smaller levels, colours weighed by their opacity */
        glTexImage2D(GL_TEXTURE_2D, lv++, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, a.data());
        if (w == 1 && h == 1) break;
        int W2 = std::max(1, w / 2), H2 = std::max(1, h / 2); b.assign((size_t)W2 * H2 * 4, 0);
        for (int y = 0; y < H2; y++) for (int x = 0; x < W2; x++) {
            int s[4] = { 0, 0, 0, 0 }; for (int j = 0; j < 2; j++) for (int i = 0; i < 2; i++) { const unsigned char *q = &a[((size_t)std::min(h - 1, y * 2 + j) * w + std::min(w - 1, x * 2 + i)) * 4]; for (int k = 0; k < 3; k++) s[k] += q[k] * q[3]; s[3] += q[3]; }
            for (int k = 0; k < 3; k++) b[((size_t)y * W2 + x) * 4 + k] = (unsigned char)(s[3] ? s[k] / s[3] : 0);
            b[((size_t)y * W2 + x) * 4 + 3] = (unsigned char)(s[3] / 4); }
        a.swap(b); w = W2; h = H2;
    }
}
static int window(HINSTANCE inst)
{
    WNDCLASSEXW c; memset(&c, 0, sizeof c); c.cbSize = sizeof c; c.style = CS_OWNDC; c.lpfnWndProc = proc; c.hInstance = inst; c.hIcon = LoadIconW(inst, MAKEINTRESOURCEW(1)); c.hCursor = LoadCursorW(NULL, IDC_ARROW); c.lpszClassName = L"DarkSquadronLauncher";
    RegisterClassExW(&c); float k = std::max(1.f, GetDpiForSystem() / 96.f); RECT a; SystemParametersInfoW(SPI_GETWORKAREA, 0, &a, 0);
    k = std::min(k, std::min((a.right - a.left) * 0.95f / 1120, (a.bottom - a.top) * 0.9f / 700));
    RECT r = { 0, 0, (LONG)(1120 * k), (LONG)(700 * k) }; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE); int w = r.right - r.left, h = r.bottom - r.top;
    HWND wnd = CreateWindowExW(0, c.lpszClassName, L"Dark Squadron", WS_OVERLAPPEDWINDOW, a.left + (a.right - a.left - w) / 2, a.top + (a.bottom - a.top - h) / 2, w, h, NULL, NULL, inst, NULL);
    PIXELFORMATDESCRIPTOR pf; memset(&pf, 0, sizeof pf); pf.nSize = sizeof pf; pf.nVersion = 1; pf.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER; pf.cColorBits = 32;
    HDC dc = GetDC(wnd); HGLRC gl; SetPixelFormat(dc, ChoosePixelFormat(dc, &pf), &pf); gl = wglCreateContext(dc);
    if (!gl || !wglMakeCurrent(dc, gl)) { MessageBoxW(wnd, L"This window needs OpenGL. You can install without it: drag the prototype's folder onto Install.bat.", L"Dark Squadron", MB_ICONERROR); return 1; }
    if (auto vs = (BOOL(WINAPI *)(int))(void *)wglGetProcAddress("wglSwapIntervalEXT")) vs(1);
    DragAcceptFiles(wnd, TRUE);
    ImGui::CreateContext(); ImGuiIO &io = ImGui::GetIO(); io.IniFilename = NULL; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    ImGuiStyle &st = ImGui::GetStyle(); st.WindowPadding = ImVec2(0, 0); st.WindowBorderSize = 0; st.FrameBorderSize = 1; st.DisabledAlpha = 1;
    st.Colors[ImGuiCol_FrameBg] = ImVec4(0.03f, 0.03f, 0.04f, 1); st.Colors[ImGuiCol_Border] = ImVec4(0.35f, 0.36f, 0.38f, 1); st.Colors[ImGuiCol_TextSelectedBg] = ImVec4(0.6f, 0.07f, 0.08f, 0.8f);
    st.Colors[ImGuiCol_NavCursor] = ImVec4(0.84f, 0.83f, 0.82f, 0.9f); st.Colors[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    ImGui_ImplWin32_InitForOpenGL(wnd); ImGui_ImplOpenGL2_Init();
    int n; ImFontConfig fc; fc.FontDataOwnedByAtlas = false; void *p = resource(L"FONT_MEDIUM", &n); g_med = io.Fonts->AddFontFromMemoryTTF(p, n, 18, &fc);
    wchar_t wd[MAX_PATH]; GetWindowsDirectoryW(wd, MAX_PATH); S seg = u8(W(wd) + L"\\Fonts\\segoeui.ttf");        /* letters the font has not (folder names) */
    if (is_file(wide(seg))) { ImFontConfig mc; mc.MergeMode = true; io.Fonts->AddFontFromFileTTF(seg.c_str(), 18, &mc); }
    p = resource(L"FONT_BOLD", &n); g_bold = io.Fonts->AddFontFromMemoryTTF(p, n, 22, &fc);
    load_logo(); ShowWindow(wnd, SW_SHOWDEFAULT); UpdateWindow(wnd);
    ITaskbarList3 *bar = NULL; CoCreateInstance(CLSID_TaskbarList, NULL, CLSCTX_INPROC_SERVER, IID_ITaskbarList3, (void **)&bar);
    for (MSG m; ; ) {
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); if (m.message == WM_QUIT) goto end; }
        if (g_screen == RUNNING && g_run.over) finish(wnd);
        if (g_screen == STARTING && starting()) DestroyWindow(wnd);
        if (bar) { static int was = -1; int now = g_screen == RUNNING ? (int)(g_run.part * 1000) : -2; if (now != was) { was = now; if (now < 0) bar->SetProgressState(wnd, g_screen == FAILED ? TBPF_ERROR : TBPF_NOPROGRESS); else bar->SetProgressValue(wnd, now, 1000); } }
        if (IsIconic(wnd)) { Sleep(100); continue; }
        dropped();
        ImGui_ImplOpenGL2_NewFrame(); ImGui_ImplWin32_NewFrame(); ImGui::NewFrame(); page(wnd); ImGui::Render();
        glClearColor(0, 0, 0, 1); glClear(GL_COLOR_BUFFER_BIT); ImGui_ImplOpenGL2_RenderDrawData(ImGui::GetDrawData()); SwapBuffers(dc);
        Sleep(GetForegroundWindow() == wnd ? 10 : 60);       /* the compiler needs the processor more */
    }
end:
    if (bar) bar->Release();
    if (g_run.job) { cancel(); if (g_run.reader.joinable()) g_run.reader.join(); }
    return 0;
}

/* ---- without a window ------------------------------------------------------------ */
static int prepare(void)
{
    HANDLE out = GetStdHandle(STD_OUTPUT_HANDLE), job = NULL; DWORD code = 1, n;
    auto say = [&](const S &s) { S l = s + "\n"; if (out) WriteFile(out, l.data(), (DWORD)l.size(), &n, NULL); };
    if (g_proto.state != GOOD) { say("wrong-input prototype " + g_proto.note); say(g_proto.note); return 1; }
    if (g_tril.state == BAD) { say("wrong-input trilogy " + g_tril.note); say(g_tril.note); return 1; }
    if (g_out.state != GOOD) { say(g_out.note); return 1; }
    set_install_env(); if (out) SetHandleInformation(out, HANDLE_FLAG_INHERIT, HANDLE_FLAG_INHERIT);
    HANDLE p = start_batch(g_app, L"Install.bat", out, &job);
    if (!p) { say("Windows could not start Install.bat."); return 1; }
    WaitForSingleObject(p, INFINITE); GetExitCodeProcess(p, &code); return (int)code;
}
int WINAPI wWinMain(HINSTANCE inst, HINSTANCE, LPWSTR, int)
{
    wchar_t b[2048]; GetModuleFileNameW(NULL, b, 2048); g_app = parent(b); g_data = tidy(env(L"RECOMPLAUNCHER_DATA"));
    CoInitializeEx(NULL, COINIT_APARTMENTTHREADED);
    int n; LPWSTR *v = CommandLineToArgvW(GetCommandLineW(), &n); int mode = 0; W proto, tril, out;
    for (int i = 1; i < n; i++) {
        W a = v[i];
        if (a == L"--prepare") mode = 1; else if (a == L"--play") mode = 2;
        else if (!a.compare(0, 12, L"--prototype=")) proto = a.substr(12); else if (!a.compare(0, 10, L"--trilogy=")) tril = a.substr(10); else if (!a.compare(0, 6, L"--out=")) out = a.substr(6);
        else if (a[0] != L'-') g_dropped.push_back(a);      /* a folder dropped on the program's icon */
    }
    load();
    if (!out.empty()) { put(g_out, out); g_out_chosen = true; }
    if (!proto.empty()) put(g_proto, proto);
    if (!proto.empty() || !out.empty()) check_prototype();
    if (mode == 1) put(g_tril, tril);       /* only what was asked for */
    else if (!tril.empty()) put(g_tril, tril);
    check_trilogy();
    if (mode == 1) return prepare();
    if (mode == 2) {
        if (!g_installed) return 1;
        DWORD code = 1; HANDLE p = start_batch(g_out.path, L"Launch.bat", NULL, NULL); if (!p) return 1;
        WaitForSingleObject(p, INFINITE); while (game_running()) Sleep(500);
        GetExitCodeProcess(p, &code); return (int)code;
    }
    return window(inst);
}
