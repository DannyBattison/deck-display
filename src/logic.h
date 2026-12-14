/*
 * DeckDisplay - pure logic (no Windows calls), so it can be unit tested.
 *
 * Everything the tray app *decides* lives here: how to read Steam's log, which display mode to
 * pick, when a stream has started or ended, and what the command line means.
 * Everything the tray app *does* (switch displays, draw the tray icon) lives in deckdisplay.c.
 */
#ifndef DECKDISPLAY_LOGIC_H
#define DECKDISPLAY_LOGIC_H

#include <stddef.h>
#include <stdint.h>
#include <wchar.h>

#define DD_DEFAULT_PORT         27031   /* Steam opens this UDP port for the length of a Remote Play stream */
#define DD_END_DEBOUNCE_MS      1500    /* signal must be gone this long before we call the stream over */
#define DD_LOG_MAX_AGE_SECONDS  20      /* ignore "Client resolution" lines older than this */

/* ---- Steam's UDP port ------------------------------------------------------------------- */

/* Windows reports a socket's port as a DWORD holding a network-byte-order 16-bit value.
 * Returns 1 if that raw value is the wanted port. */
int dd_port_matches(uint32_t raw_port, uint16_t wanted);

/* ---- Steam's streaming log -------------------------------------------------------------- */

/* Seconds since 1970 for a wall-clock time, treating it as UTC. Only differences matter:
 * Steam's log stamps and "now" are both local wall-clock time, so the offset cancels out. */
int64_t dd_epoch_from_civil(int year, int month, int day, int hour, int minute, int second);

/* Look through a chunk of Steam's streaming_log.txt for the newest line like
 *   [2026-12-14 15:04:25][4115.3] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS
 * and return the resolution if that line is no more than max_age_seconds old.
 * now_local_epoch must come from dd_epoch_from_civil(<current local time>).
 * Returns 1 on success (w and h are set), 0 if there is no usable line. */
int dd_parse_client_resolution(const char* text, size_t length, int64_t now_local_epoch,
                               int max_age_seconds, int* w, int* h);

/* ---- Display modes ---------------------------------------------------------------------- */

typedef struct { int w, h, hz; } dd_mode;

/* Pick the mode closest to w x h (size matters most, then refresh rate nearest 60 Hz).
 * Returns 1 and fills *out, or 0 if the list is empty. */
int dd_pick_mode(const dd_mode* modes, size_t count, int w, int h, dd_mode* out);

/* ---- Stream start / end tracking -------------------------------------------------------- */

typedef enum { DD_IDLE = 0, DD_ACTIVE, DD_SUPPRESSED } dd_state;
typedef enum { DD_NOTHING = 0, DD_START, DD_END } dd_action;

typedef struct {
    dd_state state;
    uint32_t last_seen_ms;
    uint32_t end_debounce_ms;
} dd_tracker;

void dd_tracker_init(dd_tracker* t, uint32_t end_debounce_ms);

/* Feed it one reading of "is Steam's stream port open?" every poll.
 *  - signal appears while idle and switching is enabled -> DD_START
 *  - signal gone for longer than the debounce while active -> DD_END
 *  - a stream that was already running when switching was off (or that we gave up on) is
 *    ignored until it ends, so switching never starts halfway through a game. */
dd_action dd_tracker_update(dd_tracker* t, int signal_present, uint32_t now_ms, int switching_enabled);

/* Call when a start attempt failed or the user restored manually: leave this stream alone. */
void dd_tracker_abort(dd_tracker* t);

/* ---- Remembering window positions across the switch ---------------------------------------- */

/* Which top-level windows are worth remembering? Pass the window's style and extended style bits and
 * its size. Rejects hidden windows, tool windows, windows that never take focus, and tiny ones. */
int dd_window_trackable(uint32_t style, uint32_t ex_style, int width, int height);

/* Has a window's remembered placement (normal rectangle + show state) changed? */
int dd_placement_changed(int l1, int t1, int r1, int b1, int cmd1, int l2, int t2, int r2, int b2, int cmd2);

/* ---- Virtual display driver setup --------------------------------------------------------- */

/* Case-insensitive comparison of two hex strings (used to check a download against its pinned SHA-256). */
int dd_hex_equal(const char* a, const char* b);
/* 1 if s is exactly 64 hex digits (a SHA-256 in text form). */
int dd_is_sha256_hex(const char* s);

/* Rewrite the Virtual Display Driver's shipped vdd_settings.xml: render on the given GPU, offer the
 * given resolutions at the given refresh rates, and optionally switch on the custom EDID file.
 * Returns the length written (excluding the NUL), or 0 if the XML doesn't have the expected
 * sections or the output buffer is too small. */
size_t dd_patch_vdd_settings(const char* xml, const char* gpu_name,
                             const dd_mode* modes, size_t mode_count,
                             const int* refresh_rates, size_t refresh_count,
                             int use_custom_edid, char* out, size_t out_cap);

/* Build a 128-byte EDID base block for a virtual monitor with the given name (13 characters max)
 * whose preferred mode is w x h at hz. Returns 1 on success, 0 if the arguments are unusable. */
int dd_build_edid(const char* monitor_name, int w, int h, int hz, uint8_t out[128]);

/* ---- Command line ----------------------------------------------------------------------- */

#define DD_PATH_MAX 260

typedef struct {
    int dry_run;                      /* --dry-run: watch and log, change nothing */
    int restore_only;                 /* --restore: put the displays back from the saved snapshot, then exit */
    int install_vdd;                  /* --install-vdd: (elevated) install the virtual display driver, then exit */
    int uninstall_vdd;                /* --uninstall-vdd: (elevated) remove the virtual display driver, then exit */
    int setup;                        /* --setup: run the first-run setup again */
    wchar_t vdd_package[DD_PATH_MAX]; /* --vdd-package PATH: use this driver zip instead of downloading it */
    wchar_t instance[64];             /* --instance NAME: separate single-instance lock + window title (for tests) */
    int port;                         /* --port N: UDP port that signals a stream (default 27031) */
    wchar_t data_dir[DD_PATH_MAX];    /* --data-dir PATH: where log and snapshot live ("" = default) */
    wchar_t steam_log[DD_PATH_MAX];   /* --steam-log PATH: Steam's streaming_log.txt ("" = find it) */
} dd_options;

void dd_options_default(dd_options* o);

/* argv[0] is the program name, as in main(). Unknown or malformed arguments are ignored. */
void dd_options_parse(dd_options* o, int argc, wchar_t** argv);

#endif
