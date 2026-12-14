/* Everything that touches Windows' display configuration. */
#ifndef DD_DISPLAY_H
#define DD_DISPLAY_H

#include "common.h"
#include "logic.h"

typedef struct { wchar_t name[32]; wchar_t desc[128]; DWORD flags; } Dev;

int  ListDevs(Dev* out, int max);
BOOL CurMode(const wchar_t* name, DEVMODEW* dm);
int  AttachedCount(void);

/* The virtual display we drive. Matched by the names the driver / our installer give it. */
BOOL FindVd(wchar_t* nameOut);
BOOL VdPresent(void);
int  VdModes(const wchar_t* vd, dd_mode* out, int max);

/* Switch to "virtual display only" in one step; put the virtual display's mode afterwards. */
BOOL FastSwitch(const wchar_t* vd, int w, int h, int hz);
BOOL SetVdMode(const wchar_t* vd, int w, int h, int hz);

/* Whole-layout snapshots (modern display-config API) used for exact restores. */
typedef struct { UINT32 np, nm; DISPLAYCONFIG_PATH_INFO* paths; DISPLAYCONFIG_MODE_INFO* modes; } Snap;
BOOL SnapTake(Snap* s);
BOOL SnapSave(const Snap* s, const wchar_t* file);
BOOL SnapLoad(Snap* s, const wchar_t* file);
BOOL SnapApply(const Snap* s);
void SnapFree(Snap* s);

#endif
