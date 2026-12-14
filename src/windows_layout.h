/* Remember where every window is before the displays switch, and put them back afterwards.
 *
 * When a monitor disappears Windows moves its windows onto the remaining display and shrinks them to fit,
 * and nothing expands them again when the monitor returns. Restoring each window's saved placement fixes that. */
#ifndef DD_WINDOWS_LAYOUT_H
#define DD_WINDOWS_LAYOUT_H

#include "common.h"

typedef struct WinLayout WinLayout;

/* Take a snapshot of all trackable top-level windows (including ones on other virtual desktops). */
WinLayout* WinLayout_Capture(void);
int WinLayout_Count(const WinLayout* w);

/* Put windows back. Skips windows that have closed, and ones already in the right place.
 * Returns how many windows were moved. */
int WinLayout_Restore(const WinLayout* w);

void WinLayout_Free(WinLayout* w);

#endif
