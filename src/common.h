#ifndef DD_COMMON_H
#define DD_COMMON_H

#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifndef DD_VERSION
#define DD_VERSION "dev"
#endif

/* The name Windows (and Steam's display drop-down) show for our virtual monitor. */
#define DD_DISPLAY_NAME "DeckDisplay"

/* Defined in deckdisplay.c: appends one timestamped line to the log file. */
void LogMsg(const wchar_t* fmt, ...);

#endif
