/*
 * DeckDisplay - while a Steam Remote Play stream is running, make a virtual display the ONLY active
 * display (at the streaming device's resolution) so games open there and fill the client's screen;
 * put the real monitors back when the stream ends.
 *
 * Tray icon only. The trigger is Steam listening on UDP port 27031 for the length of a stream.
 * See README.md and docs/how-it-works.md.
 */
#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#define _CRT_SECURE_NO_WARNINGS
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <shellapi.h>
#include <iphlpapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <wchar.h>

#include "common.h"
#include "display.h"
#include "logic.h"
#include "setup.h"
#include "vdd_manifest.h"
#include "windows_layout.h"

#define WM_TRAY       (WM_APP + 1)
#define TIMER_POLL    1
#define POLL_MS       250
#define IDM_HEADER    100
#define IDM_STATUS    101
#define IDM_AUTO      102
#define IDM_STARTUP   103
#define IDM_RESTORE   104
#define IDM_SETUP     105
#define IDM_LOG       106
#define IDM_EXIT      107

static dd_options g_opt;
static dd_tracker g_track;
static HWND g_hwnd;
static NOTIFYICONDATAW g_nid;
static HICON g_iconIdle, g_iconBusy;
static wchar_t g_dir[MAX_PATH], g_logPath[MAX_PATH], g_snapPath[MAX_PATH], g_markPath[MAX_PATH], g_offPath[MAX_PATH], g_lastPath[MAX_PATH], g_donePath[MAX_PATH];
static volatile LONG g_busy = 0;      /* a worker thread is running */
static volatile LONG g_abort = 0;     /* a worker asked us to leave the current stream alone */
static volatile LONG g_auto = 1;      /* automatic switching enabled */
static wchar_t g_status[96] = L"Idle";
static Snap g_snap;
static WinLayout* g_wl;               /* where every window was before the switch */

/* ---------------------------------------------------------------- logging */
void LogMsg(const wchar_t* fmt, ...) {
    wchar_t msg[700], line[800];
    char utf8[2400];
    SYSTEMTIME t;
    va_list ap;
    GetLocalTime(&t);
    va_start(ap, fmt);
    _vsnwprintf(msg, 700, fmt, ap);
    va_end(ap);
    msg[699] = 0;
    _snwprintf(line, 800, L"%02d:%02d:%02d.%03d  %s\r\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds, msg);
    line[799] = 0;
    int n = WideCharToMultiByte(CP_UTF8, 0, line, -1, utf8, sizeof utf8, NULL, NULL);
    if (n <= 1 || !g_logPath[0]) return;
    HANDLE h = CreateFileW(g_logPath, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) { DWORD w; WriteFile(h, utf8, n - 1, &w, NULL); CloseHandle(h); }
}

static BOOL FileExists(const wchar_t* p) { return GetFileAttributesW(p) != INVALID_FILE_ATTRIBUTES; }

/* ---------------------------------------------------------------- stream signal: Steam's UDP port */
static BOOL StreamSignalPresent(void) {
    static BYTE* b6; static DWORD c6; static BYTE* b4; static DWORD c4;
    DWORD sz, r;
    sz = c6;
    r = GetExtendedUdpTable(b6, &sz, FALSE, AF_INET6, UDP_TABLE_OWNER_PID, 0);
    if (r == ERROR_INSUFFICIENT_BUFFER) { free(b6); c6 = sz + 4096; b6 = (BYTE*)malloc(c6); sz = c6; r = b6 ? GetExtendedUdpTable(b6, &sz, FALSE, AF_INET6, UDP_TABLE_OWNER_PID, 0) : ERROR_OUTOFMEMORY; }
    if (r == NO_ERROR) { PMIB_UDP6TABLE_OWNER_PID t = (PMIB_UDP6TABLE_OWNER_PID)b6; for (DWORD i = 0; i < t->dwNumEntries; i++) if (dd_port_matches(t->table[i].dwLocalPort, (uint16_t)g_opt.port)) return TRUE; }
    sz = c4;
    r = GetExtendedUdpTable(b4, &sz, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0);
    if (r == ERROR_INSUFFICIENT_BUFFER) { free(b4); c4 = sz + 4096; b4 = (BYTE*)malloc(c4); sz = c4; r = b4 ? GetExtendedUdpTable(b4, &sz, FALSE, AF_INET, UDP_TABLE_OWNER_PID, 0) : ERROR_OUTOFMEMORY; }
    if (r == NO_ERROR) { PMIB_UDPTABLE_OWNER_PID t = (PMIB_UDPTABLE_OWNER_PID)b4; for (DWORD i = 0; i < t->dwNumEntries; i++) if (dd_port_matches(t->table[i].dwLocalPort, (uint16_t)g_opt.port)) return TRUE; }
    return FALSE;
}

/* ---------------------------------------------------------------- the streaming device's resolution, from Steam's log */
static void SteamLogPath(wchar_t* out, size_t n) {
    if (g_opt.steam_log[0]) { wcsncpy_s(out, n, g_opt.steam_log, _TRUNCATE); return; }
    wchar_t base[MAX_PATH] = L"";
    DWORD sz = sizeof base;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Valve\\Steam", L"SteamPath", RRF_RT_REG_SZ, NULL, base, &sz) != ERROR_SUCCESS) wcscpy(base, L"C:\\Program Files (x86)\\Steam");
    for (wchar_t* p = base; *p; p++) if (*p == L'/') *p = L'\\';
    _snwprintf(out, n, L"%s\\logs\\streaming_log.txt", base);
    out[n - 1] = 0;
}

static BOOL ReadClientRes(int* w, int* h) {
    wchar_t path[MAX_PATH];
    SteamLogPath(path, MAX_PATH);
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    LARGE_INTEGER size, pos;
    GetFileSizeEx(f, &size);
    LONGLONG want = size.QuadPart < 262144 ? size.QuadPart : 262144;
    pos.QuadPart = size.QuadPart - want;
    SetFilePointerEx(f, pos, NULL, FILE_BEGIN);
    char* buf = (char*)malloc((size_t)want + 1);
    DWORD got = 0;
    BOOL ok = FALSE;
    if (buf && ReadFile(f, buf, (DWORD)want, &got, NULL)) {
        SYSTEMTIME now;
        GetLocalTime(&now);
        int64_t t = dd_epoch_from_civil(now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
        ok = dd_parse_client_resolution(buf, got, t, DD_LOG_MAX_AGE_SECONDS, w, h);
    }
    free(buf);
    CloseHandle(f);
    return ok;
}

static BOOL LoadLastRes(int* w, int* h) {
    FILE* f = _wfopen(g_lastPath, L"r");
    if (!f) return FALSE;
    int a = 0, b = 0;
    BOOL ok = fscanf(f, "%dx%d", &a, &b) == 2 && a > 0 && b > 0;
    fclose(f);
    if (ok) { *w = a; *h = b; }
    return ok;
}
static void SaveLastRes(int w, int h) { FILE* f = _wfopen(g_lastPath, L"w"); if (f) { fprintf(f, "%dx%d", w, h); fclose(f); } }

static void ChooseMode(const wchar_t* vd, int w, int h, int* ow, int* oh, int* ohz) {
    dd_mode all[256], best;
    int n = VdModes(vd, all, 256);
    if (n > 0 && dd_pick_mode(all, (size_t)n, w, h, &best)) { *ow = best.w; *oh = best.h; *ohz = best.hz; }
    else { *ow = w; *oh = h; *ohz = 60; }
}

/* ---------------------------------------------------------------- tray state */
static void SetStatus(const wchar_t* text, BOOL busy) {
    wcsncpy_s(g_status, 96, text, _TRUNCATE);
    wchar_t tip[128];
    _snwprintf(tip, 128, L"DeckDisplay: %s%s", g_status, g_opt.dry_run ? L" (dry run)" : L"");
    tip[127] = 0;
    wcsncpy_s(g_nid.szTip, 128, tip, _TRUNCATE);
    g_nid.hIcon = busy ? g_iconBusy : g_iconIdle;
    g_nid.uFlags = NIF_ICON | NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

/* ---------------------------------------------------------------- the jobs */
static BOOL RestoreDisplays(const wchar_t* why) {
    LogMsg(L"restore (%s)", why);
    Snap s;
    BOOL have = FALSE, ok = FALSE;
    if (g_snap.np) { s = g_snap; have = TRUE; } else have = SnapLoad(&s, g_snapPath);
    if (have) {
        ok = SnapApply(&s);
        Sleep(1200);
        if (!ok || AttachedCount() < (int)s.np) { LogMsg(L"restore: retrying"); Sleep(800); ok = SnapApply(&s); Sleep(1200); }
        if (AttachedCount() < (int)s.np) ok = FALSE;
    } else if (AttachedCount() >= 2 && !VdPresent()) {
        LogMsg(L"restore: nothing to restore");
        ok = TRUE;
    }
    if (!ok && !(AttachedCount() >= 2 && !have)) {
        LogMsg(L"restore: falling back to Windows 'extend'");
        ShellExecuteW(NULL, L"open", L"DisplaySwitch.exe", L"/extend", NULL, SW_HIDE);
        Sleep(3000);
        ok = AttachedCount() >= 2;
    }
    ClipCursor(NULL);
    if (have && s.paths != g_snap.paths) SnapFree(&s);
    if (ok) { SnapFree(&g_snap); DeleteFileW(g_markPath); DeleteFileW(g_snapPath); }
    LogMsg(L"restore %s; %d display(s) attached", ok ? L"ok" : L"FAILED", AttachedCount());
    if (ok && g_wl) {
        /* Windows shrank every window that was on a real monitor to fit the virtual display: put them back */
        Sleep(1000);                                    /* let Windows settle after the monitors return */
        int total = WinLayout_Count(g_wl);
        int first = WinLayout_Restore(g_wl);
        Sleep(700);
        int second = WinLayout_Restore(g_wl);           /* a second pass catches windows that were still settling */
        LogMsg(L"windows: put back %d of %d remembered windows (%d more on the second pass)", first, total, second);
        WinLayout_Free(g_wl);
        g_wl = NULL;
    }
    return ok;
}

static DWORD WINAPI StartWorker(LPVOID p) {
    (void)p;
    DWORD t0 = GetTickCount();
    LogMsg(L"stream signal: UDP %d opened", g_opt.port);
    int cw = 1280, ch = 800;
    BOOL known = LoadLastRes(&cw, &ch);     /* start NOW with the last known resolution; correct it afterwards if needed */
    LogMsg(L"using %s resolution %dx%d to start", known ? L"last known" : L"default", cw, ch);
    wchar_t vd[32];
    BOOL haveVd = FindVd(vd);
    if (!haveVd && !g_opt.dry_run) { LogMsg(L"virtual display driver not found - doing nothing (run setup from the tray menu)"); InterlockedExchange(&g_abort, 1); InterlockedExchange(&g_busy, 0); return 0; }
    int mw, mh, mhz;
    if (haveVd) { ChooseMode(vd, cw, ch, &mw, &mh, &mhz); LogMsg(L"virtual display %s -> mode %dx%d@%d", vd, mw, mh, mhz); }
    else { mw = cw; mh = ch; mhz = 60; LogMsg(L"[dry run] virtual display driver not installed; would use %dx%d@%d", mw, mh, mhz); }
    wchar_t st[96];
    _snwprintf(st, 96, L"Streaming (%dx%d)", mw, mh);
    st[95] = 0;
    if (g_opt.dry_run) {
        int rw = 0, rh = 0;
        BOOL got = FALSE;
        for (int i = 0; i < 40 && !(got = ReadClientRes(&rw, &rh)); i++) Sleep(100);
        if (got) { LogMsg(L"[dry run] Steam log reports client resolution %dx%d (found +%lu ms after signal)", rw, rh, GetTickCount() - t0); SaveLastRes(rw, rh); }
        else LogMsg(L"[dry run] client resolution not found in Steam log");
        WinLayout* probe = WinLayout_Capture();
        LogMsg(L"[dry run] would remember %d window positions", WinLayout_Count(probe));
        WinLayout_Free(probe);
        LogMsg(L"[dry run] would snapshot layout, attach virtual display as primary, detach real monitors");
        SetStatus(st, TRUE);
        InterlockedExchange(&g_busy, 0);
        return 0;
    }
    if (!g_snap.np) {
        if (!SnapTake(&g_snap)) { LogMsg(L"could not snapshot display layout - doing nothing"); InterlockedExchange(&g_abort, 1); InterlockedExchange(&g_busy, 0); return 0; }
        SnapSave(&g_snap, g_snapPath);
    }
    HANDLE mk = CreateFileW(g_markPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (mk != INVALID_HANDLE_VALUE) CloseHandle(mk);
    WinLayout_Free(g_wl);
    g_wl = WinLayout_Capture();                 /* before the switch: afterwards Windows will already have squashed them */
    LogMsg(L"remembered %d window positions (+%lu ms after signal)", WinLayout_Count(g_wl), GetTickCount() - t0);
    BOOL ok = FastSwitch(vd, mw, mh, mhz);
    LogMsg(L"switch to virtual display only: %s (+%lu ms after signal; %d display(s) attached)", ok ? L"ok" : L"FAILED", GetTickCount() - t0, AttachedCount());
    if (!ok) {
        LogMsg(L"something failed - restoring immediately");
        RestoreDisplays(L"start failed");
        SetStatus(L"Idle", FALSE);
        InterlockedExchange(&g_abort, 1);
        InterlockedExchange(&g_busy, 0);
        return 0;
    }
    SetStatus(st, TRUE);
    int rw = 0, rh = 0;
    BOOL got = FALSE;
    for (int i = 0; i < 40 && !got; i++) { got = ReadClientRes(&rw, &rh); if (!got) Sleep(100); }
    if (got) {
        LogMsg(L"Steam log reports client resolution %dx%d (+%lu ms after signal)", rw, rh, GetTickCount() - t0);
        SaveLastRes(rw, rh);
        int nw, nh, nhz;
        ChooseMode(vd, rw, rh, &nw, &nh, &nhz);
        if (nw != mw || nh != mh) {
            BOOL m2 = SetVdMode(vd, nw, nh, nhz);
            LogMsg(L"corrected virtual display mode to %dx%d@%d: %s", nw, nh, nhz, m2 ? L"ok" : L"FAILED");
            if (m2) { _snwprintf(st, 96, L"Streaming (%dx%d)", nw, nh); st[95] = 0; SetStatus(st, TRUE); }
        }
    } else LogMsg(L"client resolution never appeared in Steam log; keeping %dx%d", mw, mh);
    InterlockedExchange(&g_busy, 0);
    return 0;
}

static DWORD WINAPI EndWorker(LPVOID p) {
    (void)p;
    LogMsg(L"stream signal: UDP %d closed", g_opt.port);
    if (g_opt.dry_run) LogMsg(L"[dry run] would restore the saved layout"); else RestoreDisplays(L"stream ended");
    SetStatus(L"Idle", FALSE);
    InterlockedExchange(&g_busy, 0);
    return 0;
}

static DWORD WINAPI ManualRestoreWorker(LPVOID p) {
    (void)p;
    RestoreDisplays(L"manual");
    SetStatus(L"Idle", FALSE);
    InterlockedExchange(&g_busy, 0);
    return 0;
}

static void Spawn(LPTHREAD_START_ROUTINE fn) {
    InterlockedExchange(&g_busy, 1);
    HANDLE t = CreateThread(NULL, 0, fn, NULL, 0, NULL);
    if (t) CloseHandle(t); else InterlockedExchange(&g_busy, 0);
}

static void OnPoll(void) {
    if (g_busy) return;
    if (InterlockedExchange(&g_abort, 0)) dd_tracker_abort(&g_track);
    dd_action a = dd_tracker_update(&g_track, StreamSignalPresent(), GetTickCount(), g_auto);
    if (a == DD_START) Spawn(StartWorker);
    else if (a == DD_END) Spawn(EndWorker);
}

/* ---------------------------------------------------------------- first-run setup */
static BOOL RunElevatedSelf(const wchar_t* args, DWORD wait_ms, DWORD* exit_code) {
    wchar_t exe[MAX_PATH];
    GetModuleFileNameW(NULL, exe, MAX_PATH);
    SHELLEXECUTEINFOW sei;
    ZeroMemory(&sei, sizeof sei);
    sei.cbSize = sizeof sei;
    sei.fMask = SEE_MASK_NOCLOSEPROCESS;
    sei.lpVerb = L"runas";
    sei.lpFile = exe;
    sei.lpParameters = args;
    sei.nShow = SW_HIDE;
    if (!ShellExecuteExW(&sei) || !sei.hProcess) return FALSE;
    BOOL done = WaitForSingleObject(sei.hProcess, wait_ms) == WAIT_OBJECT_0;
    DWORD code = 1;
    if (done) GetExitCodeProcess(sei.hProcess, &code);
    CloseHandle(sei.hProcess);
    if (exit_code) *exit_code = code;
    return done;
}

/* Returns TRUE if a copy installed elsewhere has been launched and this instance should quit. */
static BOOL RunSetup(BOOL forced) {
    if (g_opt.dry_run) return FALSE;
    BOOL has = VdPresent(), done = FileExists(g_donePath);
    if (has && done && !forced) return FALSE;

    wchar_t text[2400];
    _snwprintf(text, 2400,
        L"DeckDisplay makes Steam Remote Play fit your Steam Deck's screen.\n\n"
        L"While you stream, it turns your monitors off and uses a virtual display called \"%S\". "
        L"When the stream ends, it turns your monitors back on and puts your windows back where they were.\n\n%s",
        DD_DISPLAY_NAME,
        has ? L"The virtual display driver is already installed, so there is nothing to install.\n\nContinue?"
            : L"To do this it needs to install the Virtual Display Driver (0.2 MB, open source, signed by SignPath Foundation). "
              L"Windows will ask for permission, and may ask you to trust the publisher.\n\nInstall it now?");
    text[2399] = 0;
    if (MessageBoxW(NULL, text, L"DeckDisplay setup", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST) != IDYES) { LogMsg(L"setup declined"); return FALSE; }

    if (!has) {
        wchar_t args[1200];
        _snwprintf(args, 1200, L"--install-vdd --data-dir \"%s\"", g_dir);
        if (g_opt.vdd_package[0]) { wchar_t more[400]; _snwprintf(more, 400, L" --vdd-package \"%s\"", g_opt.vdd_package); wcscat(args, more); }
        DWORD code = 1;
        SetStatus(L"Installing virtual display driver...", TRUE);
        BOOL ran = RunElevatedSelf(args, 20 * 60 * 1000, &code);
        SetStatus(L"Idle", FALSE);
        has = VdPresent();
        if (!ran || code != 0 || !has) {
            wchar_t m[600];
            _snwprintf(m, 600, L"The virtual display driver could not be installed.\n\nSee the log for details:\n%s", g_logPath);
            MessageBoxW(NULL, m, L"DeckDisplay setup", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND | MB_TOPMOST);
            return FALSE;
        }
    }

    BOOL relaunch = FALSE;
    wchar_t installed[MAX_PATH], self[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if (MessageBoxW(NULL, L"Start DeckDisplay automatically when you sign in to Windows?\n\nIt will run quietly in the tray. DeckDisplay will copy itself to your AppData folder so it keeps working if you move or delete this file. You can turn this off any time from the tray menu.",
                    L"DeckDisplay setup", MB_YESNO | MB_ICONQUESTION | MB_SETFOREGROUND | MB_TOPMOST) == IDYES) {
        if (Setup_CopyToAppData(installed, MAX_PATH) && Setup_SetAutostart(TRUE, installed)) {
            LogMsg(L"setup: will start with Windows from %s", installed);
            if (_wcsicmp(self, installed) != 0) relaunch = TRUE;
        } else LogMsg(L"setup: could not enable start with Windows");
    }
    HANDLE f = CreateFileW(g_donePath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f != INVALID_HANDLE_VALUE) CloseHandle(f);
    MessageBoxW(NULL,
        L"Setup is finished.\n\nOne thing to check in Steam: Settings > Remote Play > Advanced Host Options > \"Primary display while streaming\" should be Default. "
        L"DeckDisplay switches the displays itself.\n\nRight-click the DeckDisplay icon in the system tray to turn it off or restore your displays.",
        L"DeckDisplay setup", MB_OK | MB_ICONINFORMATION | MB_SETFOREGROUND | MB_TOPMOST);
    if (relaunch) { ShellExecuteW(NULL, L"open", installed, NULL, NULL, SW_SHOWNORMAL); return TRUE; }
    return FALSE;
}

/* ---------------------------------------------------------------- window */
static void ShowMenu(void) {
    HMENU m = CreatePopupMenu();
    POINT pt;
    GetCursorPos(&pt);
    wchar_t hdr[96], s[128];
    _snwprintf(hdr, 96, L"DeckDisplay %S", DD_VERSION);
    hdr[95] = 0;
    _snwprintf(s, 128, L"Status: %s", g_status);
    s[127] = 0;
    AppendMenuW(m, MF_STRING | MF_GRAYED, IDM_HEADER, hdr);
    AppendMenuW(m, MF_STRING | MF_GRAYED, IDM_STATUS, s);
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING | (g_auto ? MF_CHECKED : 0), IDM_AUTO, L"Automatic switching");
    AppendMenuW(m, MF_STRING | (Setup_IsAutostart() ? MF_CHECKED : 0), IDM_STARTUP, L"Start with Windows");
    AppendMenuW(m, MF_STRING, IDM_RESTORE, L"Restore displays now");
    if (!VdPresent()) AppendMenuW(m, MF_STRING, IDM_SETUP, L"Run setup...");
    AppendMenuW(m, MF_STRING, IDM_LOG, L"Open log");
    AppendMenuW(m, MF_SEPARATOR, 0, NULL);
    AppendMenuW(m, MF_STRING, IDM_EXIT, L"Exit");
    SetForegroundWindow(g_hwnd);
    TrackPopupMenu(m, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN, pt.x, pt.y, 0, g_hwnd, NULL);
    PostMessageW(g_hwnd, WM_NULL, 0, 0);
    DestroyMenu(m);
}

static LRESULT CALLBACK WndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_TIMER: if (wp == TIMER_POLL) OnPoll(); return 0;
    case WM_TRAY: if (lp == WM_RBUTTONUP || lp == WM_CONTEXTMENU || lp == WM_LBUTTONUP) ShowMenu(); return 0;
    case WM_COMMAND:
        switch (LOWORD(wp)) {
        case IDM_AUTO:
            g_auto = !g_auto;
            if (g_auto) DeleteFileW(g_offPath);
            else { HANDLE f = CreateFileW(g_offPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL); if (f != INVALID_HANDLE_VALUE) CloseHandle(f); }
            LogMsg(L"automatic switching %s", g_auto ? L"on" : L"off");
            break;
        case IDM_STARTUP: {
            wchar_t p[MAX_PATH];
            if (Setup_IsAutostart()) Setup_SetAutostart(FALSE, NULL);
            else if (Setup_CopyToAppData(p, MAX_PATH)) Setup_SetAutostart(TRUE, p);
            break; }
        case IDM_RESTORE: if (!g_busy) { dd_tracker_abort(&g_track); Spawn(ManualRestoreWorker); } break;
        case IDM_SETUP: RunSetup(TRUE); break;
        case IDM_LOG: ShellExecuteW(NULL, L"open", L"notepad.exe", g_logPath, NULL, SW_SHOWNORMAL); break;
        case IDM_EXIT: DestroyWindow(h); break;
        }
        return 0;
    case WM_DESTROY: KillTimer(h, TIMER_POLL); Shell_NotifyIconW(NIM_DELETE, &g_nid); PostQuitMessage(0); return 0;
    }
    return DefWindowProcW(h, msg, wp, lp);
}

static void SetupPaths(void) {
    if (g_opt.data_dir[0]) wcsncpy_s(g_dir, MAX_PATH, g_opt.data_dir, _TRUNCATE);
    else { wchar_t la[MAX_PATH] = L""; GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH); _snwprintf(g_dir, MAX_PATH, L"%s\\DeckDisplay", la); }
    CreateDirectoryW(g_dir, NULL);
    _snwprintf(g_logPath, MAX_PATH, L"%s\\log.txt", g_dir);
    _snwprintf(g_snapPath, MAX_PATH, L"%s\\snapshot.bin", g_dir);
    _snwprintf(g_markPath, MAX_PATH, L"%s\\streaming.flag", g_dir);
    _snwprintf(g_offPath, MAX_PATH, L"%s\\disabled.flag", g_dir);
    _snwprintf(g_lastPath, MAX_PATH, L"%s\\lastres.txt", g_dir);
    _snwprintf(g_donePath, MAX_PATH, L"%s\\setup-done.flag", g_dir);
    WIN32_FILE_ATTRIBUTE_DATA a;
    if (GetFileAttributesExW(g_logPath, GetFileExInfoStandard, &a) && a.nFileSizeLow > 300000) {
        wchar_t old[MAX_PATH];
        _snwprintf(old, MAX_PATH, L"%s\\log.old.txt", g_dir);
        MoveFileExW(g_logPath, old, MOVEFILE_REPLACE_EXISTING);
    }
}

int WINAPI wWinMain(HINSTANCE inst, HINSTANCE prev, PWSTR cmd, int show) {
    (void)prev; (void)cmd; (void)show;
    {   /* exact window coordinates on monitors with different scaling */
        typedef BOOL (WINAPI *SetDpiCtxFn)(HANDLE);
        SetDpiCtxFn setDpi = (SetDpiCtxFn)GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetProcessDpiAwarenessContext");
        if (setDpi) setDpi((HANDLE)(INT_PTR)-4);            /* per-monitor v2 */
    }
    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    dd_options_default(&g_opt);
    if (argv) dd_options_parse(&g_opt, argc, argv);
    LocalFree(argv);
    SetupPaths();

    /* one-shot command-line modes (no tray icon) */
    if (g_opt.install_vdd || g_opt.uninstall_vdd) {
        wchar_t err[200] = L"";
        LogMsg(L"---- %s ----", g_opt.install_vdd ? L"install virtual display driver" : L"remove virtual display driver");
        int rc = g_opt.install_vdd ? Setup_InstallVdd(g_opt.vdd_package, err, 200) : Setup_UninstallVdd(err, 200);
        LogMsg(L"---- %s (code %d) ----", rc == 0 ? L"done" : L"FAILED", rc);
        return rc;
    }
    if (g_opt.restore_only) {
        LogMsg(L"---- restore from the command line ----");
        BOOL ok = RestoreDisplays(L"command line");
        return ok ? 0 : 1;
    }

    wchar_t mtxName[128], winTitle[128];
    _snwprintf(mtxName, 128, L"Local\\DeckDisplayTray%s%s", g_opt.instance[0] ? L"-" : L"", g_opt.instance);
    _snwprintf(winTitle, 128, L"DeckDisplay%s%s", g_opt.instance[0] ? L" " : L"", g_opt.instance);
    mtxName[127] = winTitle[127] = 0;
    HANDLE mtx = CreateMutexW(NULL, TRUE, mtxName);
    if (GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    if (FileExists(g_offPath)) g_auto = 0;
    dd_tracker_init(&g_track, DD_END_DEBOUNCE_MS);
    LogMsg(L"---- started v%S%s%s ----", DD_VERSION, g_opt.dry_run ? L" (dry run)" : L"", g_auto ? L"" : L" (automatic switching OFF)");

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof wc);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = inst;
    wc.lpszClassName = L"DeckDisplayWnd";
    RegisterClassW(&wc);
    g_hwnd = CreateWindowExW(0, L"DeckDisplayWnd", winTitle, WS_POPUP, 0, 0, 0, 0, NULL, NULL, inst, NULL);
    SHSTOCKICONINFO si;
    ZeroMemory(&si, sizeof si); si.cbSize = sizeof si;
    g_iconIdle = SUCCEEDED(SHGetStockIconInfo(SIID_DESKTOPPC, SHGSI_ICON | SHGSI_SMALLICON, &si)) ? si.hIcon : LoadIconW(NULL, IDI_APPLICATION);
    ZeroMemory(&si, sizeof si); si.cbSize = sizeof si;
    g_iconBusy = SUCCEEDED(SHGetStockIconInfo(SIID_WARNING, SHGSI_ICON | SHGSI_SMALLICON, &si)) ? si.hIcon : LoadIconW(NULL, IDI_EXCLAMATION);
    ZeroMemory(&g_nid, sizeof g_nid);
    g_nid.cbSize = sizeof g_nid;
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    g_nid.uCallbackMessage = WM_TRAY;
    g_nid.hIcon = g_iconIdle;
    Shell_NotifyIconW(NIM_ADD, &g_nid);
    SetStatus(g_auto ? L"Idle" : L"Idle (automatic switching off)", FALSE);

    /* crash recovery: if a previous run left the monitors switched off, put them back first */
    if (!g_opt.dry_run && FileExists(g_markPath)) { LogMsg(L"found a leftover 'streaming' marker - restoring displays"); RestoreDisplays(L"startup recovery"); }

    if (RunSetup(g_opt.setup)) {            /* a copy in AppData has been started: hand over to it */
        Shell_NotifyIconW(NIM_DELETE, &g_nid);
        CloseHandle(mtx);
        return 0;
    }
    if (!g_opt.dry_run && !VdPresent()) SetStatus(L"Setup needed (virtual display driver missing)", FALSE);

    SetTimer(g_hwnd, TIMER_POLL, POLL_MS, NULL);
    MSG m;
    while (GetMessageW(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageW(&m); }
    if (g_track.state == DD_ACTIVE && !g_opt.dry_run) RestoreDisplays(L"exit");
    LogMsg(L"---- exited ----");
    CloseHandle(mtx);
    return 0;
}
