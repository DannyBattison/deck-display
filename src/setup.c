#define UNICODE
#define _UNICODE
#define _WIN32_WINNT 0x0A00
#define _CRT_SECURE_NO_WARNINGS
#define INITGUID
#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <wintrust.h>
#include <softpub.h>
#include <setupapi.h>
#include <devpkey.h>
#include <newdev.h>
#include <shellapi.h>
#include <shlobj.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "setup.h"
#include "display.h"
#include "hash.h"
#include "logic.h"
#include "vdd_manifest.h"

static const GUID kDisplayClass = { 0x4D36E968, 0xE325, 0x11CE, { 0xBF, 0xC1, 0x08, 0x00, 0x2B, 0xE1, 0x03, 0x18 } };

static void set_err(wchar_t* err, size_t n, const wchar_t* msg) { if (err && n) wcsncpy_s(err, n, msg, _TRUNCATE); LogMsg(L"setup: %s", msg); }

BOOL Setup_IsElevated(void) {
    HANDLE t = NULL; TOKEN_ELEVATION e; DWORD n = 0; BOOL r = FALSE;
    if (OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY, &t)) {
        if (GetTokenInformation(t, TokenElevation, &e, sizeof e, &n)) r = e.TokenIsElevated != 0;
        CloseHandle(t);
    }
    return r;
}

/* ---- running helper programs ------------------------------------------------------------- */

static BOOL RunProc(const wchar_t* cmdline, DWORD timeout_ms, DWORD* exit_code) {
    wchar_t cmd[1024];
    wcsncpy_s(cmd, 1024, cmdline, _TRUNCATE);
    STARTUPINFOW si; PROCESS_INFORMATION pi;
    ZeroMemory(&si, sizeof si); si.cb = sizeof si; si.dwFlags = STARTF_USESHOWWINDOW; si.wShowWindow = SW_HIDE;
    if (!CreateProcessW(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) return FALSE;
    DWORD w = WaitForSingleObject(pi.hProcess, timeout_ms);
    DWORD code = 1;
    if (w == WAIT_OBJECT_0) GetExitCodeProcess(pi.hProcess, &code); else TerminateProcess(pi.hProcess, 1);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    if (exit_code) *exit_code = code;
    return w == WAIT_OBJECT_0;
}

/* ---- download + verify ------------------------------------------------------------------- */

static BOOL HttpDownload(const wchar_t* host, const wchar_t* path, const wchar_t* dest, DWORD max_bytes) {
    wchar_t ua[64]; _snwprintf(ua, 64, L"DeckDisplay/%S", DD_VERSION); ua[63] = 0;
    HINTERNET s = WinHttpOpen(ua, WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!s) return FALSE;
    BOOL ok = FALSE;
    HINTERNET c = WinHttpConnect(s, host, INTERNET_DEFAULT_HTTPS_PORT, 0);
    HINTERNET r = c ? WinHttpOpenRequest(c, L"GET", path, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : NULL;
    if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, NULL)) {
        DWORD status = 0, sz = sizeof status;
        WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &sz, WINHTTP_NO_HEADER_INDEX);
        if (status == 200) {
            HANDLE f = CreateFileW(dest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (f != INVALID_HANDLE_VALUE) {
                static BYTE buf[32768]; DWORD n, total = 0; ok = TRUE;
                while (WinHttpReadData(r, buf, sizeof buf, &n) && n) {
                    DWORD w; total += n;
                    if (total > max_bytes || !WriteFile(f, buf, n, &w, NULL)) { ok = FALSE; break; }
                }
                CloseHandle(f);
            }
        } else LogMsg(L"setup: download answered HTTP %lu", status);
    }
    if (r) WinHttpCloseHandle(r);
    if (c) WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok;
}

static BOOL FileHasValidSignature(const wchar_t* file) {
    WINTRUST_FILE_INFO fi; WINTRUST_DATA wd; GUID action = WINTRUST_ACTION_GENERIC_VERIFY_V2;
    ZeroMemory(&fi, sizeof fi); fi.cbStruct = sizeof fi; fi.pcwszFilePath = file;
    ZeroMemory(&wd, sizeof wd); wd.cbStruct = sizeof wd; wd.dwUIChoice = WTD_UI_NONE; wd.fdwRevocationChecks = WTD_REVOKE_NONE;
    wd.dwUnionChoice = WTD_CHOICE_FILE; wd.pFile = &fi; wd.dwStateAction = WTD_STATEACTION_VERIFY;
    LONG r = WinVerifyTrust(NULL, &action, &wd);
    wd.dwStateAction = WTD_STATEACTION_CLOSE;
    WinVerifyTrust(NULL, &action, &wd);
    return r == 0;
}

static BOOL ReadWholeFile(const wchar_t* path, char* buf, size_t cap, size_t* len) {
    HANDLE f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    DWORD n = 0; BOOL ok = ReadFile(f, buf, (DWORD)(cap - 1), &n, NULL);
    CloseHandle(f); if (ok) { buf[n] = 0; *len = n; } return ok;
}
static BOOL WriteWholeFile(const wchar_t* path, const void* data, size_t len) {
    HANDLE f = CreateFileW(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    DWORD w = 0; BOOL ok = WriteFile(f, data, (DWORD)len, &w, NULL); CloseHandle(f); return ok && w == len;
}

static void RemoveTree(const wchar_t* dir) {
    wchar_t from[MAX_PATH + 2]; _snwprintf(from, MAX_PATH, L"%s", dir); from[MAX_PATH - 1] = 0; from[wcslen(from) + 1] = 0;
    SHFILEOPSTRUCTW op; ZeroMemory(&op, sizeof op); op.wFunc = FO_DELETE; op.pFrom = from; op.fFlags = FOF_NO_UI | FOF_NOCONFIRMATION | FOF_SILENT;
    SHFileOperationW(&op);
}

/* ---- virtual device creation (what Microsoft's devcon does) ------------------------------- */

static BOOL CreateVddDevice(const wchar_t* inf_path, wchar_t* err, size_t errn) {
    GUID cls = kDisplayClass;
    HDEVINFO set = SetupDiCreateDeviceInfoList(&cls, NULL);
    if (set == INVALID_HANDLE_VALUE) { set_err(err, errn, L"could not open the device list"); return FALSE; }
    SP_DEVINFO_DATA d; ZeroMemory(&d, sizeof d); d.cbSize = sizeof d;
    BOOL ok = SetupDiCreateDeviceInfoW(set, L"Display", &cls, NULL, NULL, DICD_GENERATE_ID, &d);
    if (ok) {
        wchar_t hwid[32]; ZeroMemory(hwid, sizeof hwid); wcsncpy_s(hwid, 30, VDD_HWID, _TRUNCATE);
        ok = SetupDiSetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, (const BYTE*)hwid, (DWORD)((wcslen(hwid) + 2) * sizeof(wchar_t)));
    }
    if (ok) ok = SetupDiCallClassInstaller(DIF_REGISTERDEVICE, set, &d);
    if (ok) {
        const wchar_t* nice = L"" DD_DISPLAY_NAME;
        SetupDiSetDeviceRegistryPropertyW(set, &d, SPDRP_FRIENDLYNAME, (const BYTE*)nice, (DWORD)((wcslen(nice) + 1) * sizeof(wchar_t)));
    }
    SetupDiDestroyDeviceInfoList(set);
    if (!ok) { set_err(err, errn, L"could not create the virtual display device"); return FALSE; }
    BOOL reboot = FALSE;
    if (!UpdateDriverForPlugAndPlayDevicesW(NULL, VDD_HWID, inf_path, INSTALLFLAG_FORCE, &reboot)) {
        wchar_t m[96]; _snwprintf(m, 96, L"driver install failed (error %lu)", GetLastError()); m[95] = 0; set_err(err, errn, m); return FALSE;
    }
    return TRUE;
}

static BOOL WaitForVd(int seconds) {
    for (int i = 0; i < seconds * 4; i++) { if (VdPresent()) return TRUE; Sleep(250); }
    return FALSE;
}

/* ---- install ----------------------------------------------------------------------------- */

static const dd_mode kModes[] = { { 1280, 720, 60 }, { 1280, 800, 60 }, { 1920, 1080, 60 }, { 1920, 1200, 60 }, { 2560, 1440, 60 }, { 2560, 1600, 60 }, { 3840, 2160, 60 } };
static const int kRates[] = { 60, 90, 120 };

static BOOL WriteSettings(const wchar_t* extracted_dir, int custom_edid) {
    wchar_t src[MAX_PATH], dst[MAX_PATH], edid_path[MAX_PATH];
    static char xml[65536], out[65536];
    size_t n = 0;
    _snwprintf(src, MAX_PATH, L"%s\\vdd_settings.xml", extracted_dir);
    if (!ReadWholeFile(src, xml, sizeof xml, &n)) { LogMsg(L"setup: cannot read the driver's settings file"); return FALSE; }
    CreateDirectoryW(VDD_DATA_DIR, NULL);
    _snwprintf(dst, MAX_PATH, L"%s\\vdd_settings.original.xml", VDD_DATA_DIR);
    WriteWholeFile(dst, xml, n);

    /* render on the GPU that drives the main display */
    char gpu[128] = "default"; Dev d[64]; int cnt = ListDevs(d, 64);
    for (int i = 0; i < cnt; i++) if ((d[i].flags & DISPLAY_DEVICE_PRIMARY_DEVICE)) { WideCharToMultiByte(CP_UTF8, 0, d[i].desc, -1, gpu, sizeof gpu, NULL, NULL); break; }

    size_t len = dd_patch_vdd_settings(xml, gpu, kModes, sizeof kModes / sizeof kModes[0], kRates, sizeof kRates / sizeof kRates[0], custom_edid, out, sizeof out);
    if (!len) { LogMsg(L"setup: could not patch the driver's settings file"); return FALSE; }
    _snwprintf(dst, MAX_PATH, L"%s\\vdd_settings.xml", VDD_DATA_DIR);
    if (!WriteWholeFile(dst, out, len)) return FALSE;

    _snwprintf(edid_path, MAX_PATH, L"%s\\user_edid.bin", VDD_DATA_DIR);
    if (custom_edid) {
        uint8_t edid[128];
        if (!dd_build_edid(DD_DISPLAY_NAME, 1280, 800, 60, edid) || !WriteWholeFile(edid_path, edid, sizeof edid)) return FALSE;
    } else DeleteFileW(edid_path);
    LogMsg(L"setup: wrote driver settings (GPU \"%S\", custom monitor name %s)", gpu, custom_edid ? L"on" : L"off");
    return TRUE;
}

int Setup_InstallVdd(const wchar_t* local_zip, wchar_t* err, size_t errn) {
    if (!Setup_IsElevated()) { set_err(err, errn, L"administrator rights are needed to install the driver"); return 2; }
    if (VdPresent()) { LogMsg(L"setup: the virtual display driver is already installed"); return 0; }

    Snap pre; BOOL havePre = SnapTake(&pre);          /* the desktop as it is now, so we can put it back */
    wchar_t tmp[MAX_PATH], zip[MAX_PATH], dir[MAX_PATH], inf[MAX_PATH], dll[MAX_PATH], cmd[1024];
    GetTempPathW(MAX_PATH, tmp);
    _snwprintf(dir, MAX_PATH, L"%sDeckDisplay-vdd-%lu", tmp, GetTickCount()); dir[MAX_PATH - 1] = 0;
    CreateDirectoryW(dir, NULL);
    int rc = 1;

    _snwprintf(zip, MAX_PATH, L"%s\\%s", dir, VDD_ZIP_NAME);
    if (local_zip && *local_zip) { LogMsg(L"setup: using local driver package %s", local_zip); if (!CopyFileW(local_zip, zip, FALSE)) { set_err(err, errn, L"cannot read the local driver package"); goto done; } }
    else {
        LogMsg(L"setup: downloading driver %S from github.com", VDD_VERSION);
        if (!HttpDownload(VDD_HOST, VDD_URL_PATH, zip, VDD_SIZE + 4096)) { set_err(err, errn, L"download failed - check your internet connection"); goto done; }
    }
    char hex[65];
    if (!dd_sha256_file_hex(zip, hex) || !dd_hex_equal(hex, VDD_SHA256)) { set_err(err, errn, L"the driver package does not match its expected checksum - not installing"); goto done; }
    LogMsg(L"setup: checksum verified");

    _snwprintf(cmd, 1024, L"\"%s\\System32\\tar.exe\" -xf \"%s\" -C \"%s\"", _wgetenv(L"SystemRoot") ? _wgetenv(L"SystemRoot") : L"C:\\Windows", zip, dir);
    DWORD code = 1;
    if (!RunProc(cmd, 60000, &code) || code != 0) { set_err(err, errn, L"could not unpack the driver package"); goto done; }
    _snwprintf(inf, MAX_PATH, L"%s\\MttVDD.inf", dir); _snwprintf(dll, MAX_PATH, L"%s\\MttVDD.dll", dir);
    if (GetFileAttributesW(inf) == INVALID_FILE_ATTRIBUTES || GetFileAttributesW(dll) == INVALID_FILE_ATTRIBUTES) { set_err(err, errn, L"the driver package is missing files"); goto done; }
    if (!FileHasValidSignature(dll)) { set_err(err, errn, L"the driver's digital signature is not valid - not installing"); goto done; }
    LogMsg(L"setup: signature valid");

    int custom_edid = 1;
    if (!WriteSettings(dir, custom_edid)) { set_err(err, errn, L"could not write the driver settings"); goto done; }

    _snwprintf(cmd, 1024, L"pnputil.exe /add-driver \"%s\" /install", inf);
    LogMsg(L"setup: staging the driver (Windows may ask you to trust the publisher - choose Install)");
    if (!RunProc(cmd, 600000, &code)) { set_err(err, errn, L"driver staging timed out (was the publisher prompt left unanswered?)"); goto done; }
    if (!CreateVddDevice(inf, err, errn)) goto done;

    if (!WaitForVd(20) && custom_edid) {
        LogMsg(L"setup: the virtual display did not appear with the custom monitor name; retrying without it");
        custom_edid = 0; WriteSettings(dir, 0);
        wchar_t id[200] = L""; (void)id;
        RunProc(L"pnputil.exe /scan-devices", 30000, NULL);
        WaitForVd(20);
    }
    if (!VdPresent()) { set_err(err, errn, L"the driver installed but no virtual display appeared"); goto done; }
    LogMsg(L"setup: virtual display present (custom monitor name %s)", custom_edid ? L"on" : L"off");
    rc = 0;

done:
    if (havePre) {                                     /* keep the extra screen out of the desktop until a stream needs it */
        Sleep(1500);
        for (int i = 0; i < 3 && !SnapApply(&pre); i++) Sleep(1000);
        SnapFree(&pre);
        LogMsg(L"setup: desktop layout restored (%d display(s))", AttachedCount());
    }
    RemoveTree(dir);
    return rc;
}

/* ---- uninstall --------------------------------------------------------------------------- */

int Setup_UninstallVdd(wchar_t* err, size_t errn) {
    if (!Setup_IsElevated()) { set_err(err, errn, L"administrator rights are needed to remove the driver"); return 2; }
    GUID cls = kDisplayClass;
    HDEVINFO set = SetupDiGetClassDevsW(&cls, NULL, NULL, 0);
    if (set == INVALID_HANDLE_VALUE) { set_err(err, errn, L"could not list devices"); return 1; }
    int removed = 0; wchar_t oem[MAX_PATH] = L"";
    SP_DEVINFO_DATA d; d.cbSize = sizeof d;
    for (DWORD i = 0; SetupDiEnumDeviceInfo(set, i, &d); i++) {
        wchar_t hwid[512]; DWORD type = 0;
        if (!SetupDiGetDeviceRegistryPropertyW(set, &d, SPDRP_HARDWAREID, &type, (PBYTE)hwid, sizeof hwid, NULL)) continue;
        if (_wcsicmp(hwid, VDD_HWID) != 0) continue;
        DEVPROPTYPE pt; wchar_t inf[MAX_PATH] = L"";
        if (SetupDiGetDevicePropertyW(set, &d, &DEVPKEY_Device_DriverInfPath, &pt, (PBYTE)inf, sizeof inf, NULL, 0)) wcsncpy_s(oem, MAX_PATH, inf, _TRUNCATE);
        if (SetupDiCallClassInstaller(DIF_REMOVE, set, &d)) removed++;
    }
    SetupDiDestroyDeviceInfoList(set);
    if (*oem) SetupUninstallOEMInfW(oem, SUOI_FORCEDELETE, NULL);
    RemoveTree(VDD_DATA_DIR);
    LogMsg(L"setup: removed %d virtual display device(s); driver package %s", removed, *oem ? oem : L"(none found)");
    return 0;
}

/* ---- start with Windows + copy to AppData ------------------------------------------------ */

#define RUN_KEY L"Software\\Microsoft\\Windows\\CurrentVersion\\Run"

BOOL Setup_IsAutostart(void) {
    return RegGetValueW(HKEY_CURRENT_USER, RUN_KEY, L"DeckDisplay", RRF_RT_REG_SZ, NULL, NULL, NULL) == ERROR_SUCCESS;
}

BOOL Setup_SetAutostart(BOOL on, const wchar_t* exe_path) {
    HKEY k;
    if (RegOpenKeyExW(HKEY_CURRENT_USER, RUN_KEY, 0, KEY_SET_VALUE, &k) != ERROR_SUCCESS) return FALSE;
    LONG r;
    if (on) { wchar_t v[MAX_PATH + 4]; _snwprintf(v, MAX_PATH + 3, L"\"%s\"", exe_path); v[MAX_PATH + 3] = 0; r = RegSetValueExW(k, L"DeckDisplay", 0, REG_SZ, (const BYTE*)v, (DWORD)((wcslen(v) + 1) * sizeof(wchar_t))); }
    else { r = RegDeleteValueW(k, L"DeckDisplay"); if (r == ERROR_FILE_NOT_FOUND) r = ERROR_SUCCESS; }
    RegCloseKey(k);
    return r == ERROR_SUCCESS;
}

BOOL Setup_CopyToAppData(wchar_t* installed, size_t chars) {
    wchar_t self[MAX_PATH], la[MAX_PATH], dir[MAX_PATH];
    GetModuleFileNameW(NULL, self, MAX_PATH);
    if (!GetEnvironmentVariableW(L"LOCALAPPDATA", la, MAX_PATH)) return FALSE;
    _snwprintf(dir, MAX_PATH, L"%s\\DeckDisplay", la); CreateDirectoryW(dir, NULL);
    _snwprintf(installed, chars, L"%s\\DeckDisplay.exe", dir);
    if (!_wcsicmp(self, installed)) return TRUE;
    return CopyFileW(self, installed, FALSE);
}
