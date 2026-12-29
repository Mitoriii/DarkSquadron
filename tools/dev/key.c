/* key.exe VK DOWN_MS : post a key press to the game's window (found by its process's visible top-level windows) */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
static HWND found;
static BOOL CALLBACK cb(HWND w, LPARAM l)
{
    char t[256] = "", c[64] = "";
    GetWindowTextA(w, t, sizeof t); GetClassNameA(w, c, sizeof c);
    if (IsWindowVisible(w)) { printf("window %p class '%s' title '%s'\n", (void *)w, c, t); if (!found && t[0]) found = w; }
    return TRUE;
}
int main(int argc, char **argv)
{
    int vk = argc > 1 ? (int)strtol(argv[1], NULL, 0) : 'A', ms = argc > 2 ? atoi(argv[2]) : 500;
    EnumWindows(cb, 0);
    if (!found) { printf("no window\n"); return 1; }
    PostMessageA(found, WM_KEYDOWN, vk, 1);
    Sleep(ms);
    PostMessageA(found, WM_KEYUP, vk, 0xC0000001);
    printf("sent vk %d for %d ms to %p\n", vk, ms, (void *)found);
    return 0;
}
