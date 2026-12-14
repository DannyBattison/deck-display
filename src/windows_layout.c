#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <dwmapi.h>
#include <stdlib.h>
#include <string.h>

#include "windows_layout.h"
#include "logic.h"

typedef struct { HWND h; DWORD pid; WINDOWPLACEMENT wp; } Entry;
struct WinLayout { Entry* e; int n, cap; DWORD self; };

#define CLOAKED_SHELL 2   /* DWM_CLOAKED_SHELL: the window is on another virtual desktop */

static BOOL IsShellClass(const wchar_t* c) {
    static const wchar_t* skip[] = { L"Progman", L"WorkerW", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd",
                                     L"Windows.UI.Core.CoreWindow", L"DeckDisplayWnd", L"NotifyIconOverflowWindow" };
    for (size_t i = 0; i < sizeof skip / sizeof skip[0]; i++) if (!wcscmp(c, skip[i])) return TRUE;
    return FALSE;
}

static BOOL CALLBACK Collect(HWND h, LPARAM lp) {
    WinLayout* w = (WinLayout*)lp;
    if (GetWindow(h, GW_OWNER)) return TRUE;                    /* dialogs and popups follow their owner */
    DWORD cloaked = 0;
    DwmGetWindowAttribute(h, 14 /* DWMWA_CLOAKED */, &cloaked, sizeof cloaked);
    if (cloaked && cloaked != CLOAKED_SHELL) return TRUE;       /* hidden by the app/system, not just another desktop */
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    if (pid == w->self) return TRUE;
    WINDOWPLACEMENT wp;
    ZeroMemory(&wp, sizeof wp);
    wp.length = sizeof wp;
    if (!GetWindowPlacement(h, &wp)) return TRUE;
    /* judge size by the window's normal rectangle: a minimized window's current rectangle is a tiny icon-sized box */
    int nw = wp.rcNormalPosition.right - wp.rcNormalPosition.left, nh = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;
    if (!dd_window_trackable((uint32_t)GetWindowLongW(h, GWL_STYLE), (uint32_t)GetWindowLongW(h, GWL_EXSTYLE), nw, nh)) return TRUE;
    wchar_t cls[80] = L"";
    GetClassNameW(h, cls, 80);
    if (IsShellClass(cls)) return TRUE;
    if (w->n == w->cap) {
        int cap = w->cap ? w->cap * 2 : 128;
        Entry* e = (Entry*)realloc(w->e, (size_t)cap * sizeof(Entry));
        if (!e) return FALSE;
        w->e = e;
        w->cap = cap;
    }
    w->e[w->n].h = h;
    w->e[w->n].pid = pid;
    w->e[w->n].wp = wp;
    w->n++;
    return TRUE;
}

WinLayout* WinLayout_Capture(void) {
    WinLayout* w = (WinLayout*)calloc(1, sizeof *w);
    if (!w) return NULL;
    w->self = GetCurrentProcessId();
    EnumWindows(Collect, (LPARAM)w);
    return w;
}

int WinLayout_Count(const WinLayout* w) { return w ? w->n : 0; }

int WinLayout_Restore(const WinLayout* w) {
    int moved = 0;
    if (!w) return 0;
    for (int i = 0; i < w->n; i++) {
        const Entry* e = &w->e[i];
        if (!IsWindow(e->h)) continue;
        DWORD pid = 0;
        GetWindowThreadProcessId(e->h, &pid);
        if (pid != e->pid) continue;                            /* the handle was reused by a different program */
        WINDOWPLACEMENT cur;
        ZeroMemory(&cur, sizeof cur);
        cur.length = sizeof cur;
        if (!GetWindowPlacement(e->h, &cur)) continue;
        const RECT* a = &e->wp.rcNormalPosition;
        const RECT* b = &cur.rcNormalPosition;
        if (!dd_placement_changed(a->left, a->top, a->right, a->bottom, (int)e->wp.showCmd, b->left, b->top, b->right, b->bottom, (int)cur.showCmd)) continue;

        WINDOWPLACEMENT put = e->wp;
        put.flags |= WPF_ASYNCWINDOWPLACEMENT;                  /* never hang on a program that isn't responding */
        if (put.showCmd == SW_SHOWMINIMIZED) put.showCmd = SW_SHOWMINNOACTIVE;
        else if (put.showCmd != SW_SHOWMAXIMIZED) put.showCmd = SW_SHOWNOACTIVATE;   /* don't steal focus */
        if (SetWindowPlacement(e->h, &put)) moved++;
    }
    return moved;
}

void WinLayout_Free(WinLayout* w) {
    if (!w) return;
    free(w->e);
    free(w);
}
