#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#define _CRT_SECURE_NO_WARNINGS
#include "display.h"

#include <stdlib.h>
#include <string.h>
#include <wchar.h>

int ListDevs(Dev* out, int max) {
    int n = 0;
    for (DWORD i = 0; i < 64 && n < max; i++) {
        DISPLAY_DEVICEW dd;
        ZeroMemory(&dd, sizeof dd);
        dd.cb = sizeof dd;
        if (!EnumDisplayDevicesW(NULL, i, &dd, 0)) break;
        wcsncpy_s(out[n].name, 32, dd.DeviceName, _TRUNCATE);
        wcsncpy_s(out[n].desc, 128, dd.DeviceString, _TRUNCATE);
        out[n].flags = dd.StateFlags;
        n++;
    }
    return n;
}

BOOL CurMode(const wchar_t* name, DEVMODEW* dm) {
    ZeroMemory(dm, sizeof *dm);
    dm->dmSize = sizeof *dm;
    return EnumDisplaySettingsW(name, ENUM_CURRENT_SETTINGS, dm);
}

int AttachedCount(void) {
    Dev d[64];
    int n = ListDevs(d, 64), c = 0;
    for (int i = 0; i < n; i++)
        if (d[i].flags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) c++;
    return c;
}

static BOOL IsOurVd(const wchar_t* desc) {
    return wcsstr(desc, L"" DD_DISPLAY_NAME) != NULL || wcsstr(desc, L"Virtual Display Driver") != NULL;
}

BOOL FindVd(wchar_t* nameOut) {
    Dev d[64];
    int n = ListDevs(d, 64);
    for (int i = 0; i < n; i++)
        if (IsOurVd(d[i].desc)) { wcscpy(nameOut, d[i].name); return TRUE; }
    return FALSE;
}

BOOL VdPresent(void) {
    wchar_t n[32];
    return FindVd(n);
}

int VdModes(const wchar_t* vd, dd_mode* out, int max) {
    int n = 0;
    for (DWORD i = 0; n < max; i++) {
        DEVMODEW dm;
        ZeroMemory(&dm, sizeof dm);
        dm.dmSize = sizeof dm;
        if (!EnumDisplaySettingsW(vd, i, &dm)) break;
        if (dm.dmBitsPerPel != 32) continue;
        out[n].w = (int)dm.dmPelsWidth;
        out[n].h = (int)dm.dmPelsHeight;
        out[n].hz = (int)dm.dmDisplayFrequency;
        n++;
    }
    return n;
}

static BOOL ApplyPending(void) {
    return ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL;
}

static BOOL StageDetachOthers(const wchar_t* keep) {
    Dev d[64];
    int n = ListDevs(d, 64);
    for (int i = 0; i < n; i++) {
        if (!(d[i].flags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) || !wcscmp(d[i].name, keep)) continue;
        DEVMODEW dm;
        if (!CurMode(d[i].name, &dm)) continue;
        dm.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
        dm.dmPosition.x = 0;
        dm.dmPosition.y = 0;
        dm.dmPelsWidth = 0;
        dm.dmPelsHeight = 0;
        LONG r = ChangeDisplaySettingsExW(d[i].name, &dm, NULL, CDS_UPDATEREGISTRY | CDS_NORESET, NULL);
        if (r != DISP_CHANGE_SUCCESSFUL) { LogMsg(L"detach staging failed for %s code %ld", d[i].name, r); return FALSE; }
    }
    return TRUE;
}

/* Stage the virtual display as primary at 0,0 in the wanted mode, stage every real monitor as
 * detached, then apply ONCE (about half a second, versus about a second per separate step). */
BOOL FastSwitch(const wchar_t* vd, int w, int h, int hz) {
    DEVMODEW dm;
    ZeroMemory(&dm, sizeof dm);
    dm.dmSize = sizeof dm;
    dm.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY | DM_BITSPERPEL;
    dm.dmPosition.x = 0;
    dm.dmPosition.y = 0;
    dm.dmPelsWidth = w;
    dm.dmPelsHeight = h;
    dm.dmDisplayFrequency = hz;
    dm.dmBitsPerPel = 32;
    LONG r = ChangeDisplaySettingsExW(vd, &dm, NULL, CDS_UPDATEREGISTRY | CDS_NORESET | CDS_SET_PRIMARY, NULL);
    if (r != DISP_CHANGE_SUCCESSFUL) { LogMsg(L"fast switch: virtual display staging failed code %ld", r); return FALSE; }
    if (!StageDetachOthers(vd)) return FALSE;
    return ApplyPending();
}

BOOL SetVdMode(const wchar_t* vd, int w, int h, int hz) {
    DEVMODEW dm;
    if (!CurMode(vd, &dm)) return FALSE;
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    dm.dmPelsWidth = w;
    dm.dmPelsHeight = h;
    dm.dmDisplayFrequency = hz;
    return ChangeDisplaySettingsExW(vd, &dm, NULL, 0, NULL) == DISP_CHANGE_SUCCESSFUL;
}

/* ---- snapshots --------------------------------------------------------------------------- */

#define SNAP_MAGIC 0x31534444u   /* "DDS1" */

void SnapFree(Snap* s) { free(s->paths); free(s->modes); memset(s, 0, sizeof *s); }

BOOL SnapTake(Snap* s) {
    UINT32 np = 0, nm = 0;
    memset(s, 0, sizeof *s);
    if (GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm) != ERROR_SUCCESS) return FALSE;
    s->paths = (DISPLAYCONFIG_PATH_INFO*)calloc(np ? np : 1, sizeof(DISPLAYCONFIG_PATH_INFO));
    s->modes = (DISPLAYCONFIG_MODE_INFO*)calloc(nm ? nm : 1, sizeof(DISPLAYCONFIG_MODE_INFO));
    if (!s->paths || !s->modes ||
        QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, s->paths, &nm, s->modes, NULL) != ERROR_SUCCESS) {
        SnapFree(s);
        return FALSE;
    }
    s->np = np;
    s->nm = nm;
    return TRUE;
}

BOOL SnapSave(const Snap* s, const wchar_t* file) {
    HANDLE h = CreateFileW(file, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD w, magic = SNAP_MAGIC;
    BOOL ok = WriteFile(h, &magic, 4, &w, NULL) && WriteFile(h, &s->np, 4, &w, NULL) && WriteFile(h, &s->nm, 4, &w, NULL) &&
              WriteFile(h, s->paths, s->np * (DWORD)sizeof(DISPLAYCONFIG_PATH_INFO), &w, NULL) &&
              WriteFile(h, s->modes, s->nm * (DWORD)sizeof(DISPLAYCONFIG_MODE_INFO), &w, NULL);
    CloseHandle(h);
    return ok;
}

BOOL SnapLoad(Snap* s, const wchar_t* file) {
    HANDLE h = CreateFileW(file, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    DWORD r, magic = 0;
    UINT32 np = 0, nm = 0;
    memset(s, 0, sizeof *s);
    if (!ReadFile(h, &magic, 4, &r, NULL) || magic != SNAP_MAGIC || !ReadFile(h, &np, 4, &r, NULL) ||
        !ReadFile(h, &nm, 4, &r, NULL) || np > 32 || nm > 128) {
        CloseHandle(h);
        return FALSE;
    }
    s->paths = (DISPLAYCONFIG_PATH_INFO*)calloc(np ? np : 1, sizeof(DISPLAYCONFIG_PATH_INFO));
    s->modes = (DISPLAYCONFIG_MODE_INFO*)calloc(nm ? nm : 1, sizeof(DISPLAYCONFIG_MODE_INFO));
    BOOL ok = s->paths && s->modes && ReadFile(h, s->paths, np * (DWORD)sizeof(DISPLAYCONFIG_PATH_INFO), &r, NULL) &&
              ReadFile(h, s->modes, nm * (DWORD)sizeof(DISPLAYCONFIG_MODE_INFO), &r, NULL);
    CloseHandle(h);
    if (!ok) { SnapFree(s); return FALSE; }
    s->np = np;
    s->nm = nm;
    return TRUE;
}

BOOL SnapApply(const Snap* s) {
    LONG r = SetDisplayConfig(s->np, s->paths, s->nm, s->modes,
                              SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    if (r != ERROR_SUCCESS) LogMsg(L"restore: SetDisplayConfig failed %ld", r);
    return r == ERROR_SUCCESS;
}
