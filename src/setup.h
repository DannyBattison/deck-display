/* First-run setup: install / remove the virtual display driver, and "start with Windows". */
#ifndef DD_SETUP_H
#define DD_SETUP_H

#include "common.h"

BOOL Setup_IsElevated(void);

/* Needs administrator rights. Downloads (or uses local_zip), verifies, installs and names the virtual
 * display, then puts the desktop back the way it was. Returns 0 on success; err gets a short reason. */
int Setup_InstallVdd(const wchar_t* local_zip, wchar_t* err, size_t err_chars);
int Setup_UninstallVdd(wchar_t* err, size_t err_chars);

/* Per-user "start with Windows" (HKCU Run key, no administrator rights needed). */
BOOL Setup_IsAutostart(void);
BOOL Setup_SetAutostart(BOOL on, const wchar_t* exe_path);

/* Copy this exe to %LOCALAPPDATA%\DeckDisplay\DeckDisplay.exe (if it isn't already there). */
BOOL Setup_CopyToAppData(wchar_t* installed_path, size_t chars);

#endif
