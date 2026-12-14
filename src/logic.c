#define _CRT_SECURE_NO_WARNINGS
#include "logic.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------------------------ */

int dd_port_matches(uint32_t raw_port, uint16_t wanted) {
    uint16_t net = (uint16_t)(raw_port & 0xFFFFu);
    uint16_t host = (uint16_t)((net << 8) | (net >> 8));
    return host == wanted;
}

/* ------------------------------------------------------------------------------------------ */

/* days_from_civil, public domain (Howard Hinnant). */
int64_t dd_epoch_from_civil(int year, int month, int day, int hour, int minute, int second) {
    int y = year - (month <= 2);
    int64_t era = (y >= 0 ? y : y - 399) / 400;
    int64_t yoe = y - era * 400;
    int64_t mp = (month + 9) % 12;
    int64_t doy = (153 * mp + 2) / 5 + day - 1;
    int64_t doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    int64_t days = era * 146097 + doe - 719468;
    return days * 86400 + hour * 3600 + minute * 60 + second;
}

static const char KEY[] = "Client resolution: ";

int dd_parse_client_resolution(const char* text, size_t length, int64_t now_local_epoch,
                               int max_age_seconds, int* w, int* h) {
    const size_t klen = sizeof KEY - 1;
    const char* last = NULL;
    if (!text || !w || !h || length < klen) return 0;

    for (size_t i = 0; i + klen <= length; i++)
        if (memcmp(text + i, KEY, klen) == 0) last = text + i;     /* the log is chronological: last = newest */
    if (!last) return 0;

    /* the "[YYYY-MM-DD HH:MM:SS]" stamp at the start of that line */
    const char* line = last;
    while (line > text && line[-1] != '\n') line--;
    char stamp[48];
    size_t n = (size_t)(last - line);
    if (n >= sizeof stamp) n = sizeof stamp - 1;
    memcpy(stamp, line, n);
    stamp[n] = 0;
    int Y, M, D, hh, mm, ss;
    if (sscanf(stamp, "[%d-%d-%d %d:%d:%d]", &Y, &M, &D, &hh, &mm, &ss) != 6) return 0;

    int64_t age = now_local_epoch - dd_epoch_from_civil(Y, M, D, hh, mm, ss);
    if (age < 0) age = -age;
    if (age > max_age_seconds) return 0;

    char num[32];
    size_t remaining = length - (size_t)(last - text) - klen;
    size_t m2 = remaining < sizeof num - 1 ? remaining : sizeof num - 1;
    memcpy(num, last + klen, m2);
    num[m2] = 0;
    int cw = 0, ch = 0;
    if (sscanf(num, "%dx%d", &cw, &ch) != 2 || cw <= 0 || ch <= 0) return 0;
    *w = cw;
    *h = ch;
    return 1;
}

/* ------------------------------------------------------------------------------------------ */

int dd_pick_mode(const dd_mode* modes, size_t count, int w, int h, dd_mode* out) {
    long best = -1;
    int found = 0;
    for (size_t i = 0; i < count; i++) {
        long score = labs((long)modes[i].w - w) * 10000L + labs((long)modes[i].h - h) * 10000L
                   + labs((long)modes[i].hz - 60);
        if (!found || score < best) { best = score; *out = modes[i]; found = 1; }
    }
    return found;
}

/* ------------------------------------------------------------------------------------------ */

void dd_tracker_init(dd_tracker* t, uint32_t end_debounce_ms) {
    t->state = DD_IDLE;
    t->last_seen_ms = 0;
    t->end_debounce_ms = end_debounce_ms;
}

dd_action dd_tracker_update(dd_tracker* t, int signal_present, uint32_t now_ms, int switching_enabled) {
    if (signal_present) {
        t->last_seen_ms = now_ms;
        if (t->state == DD_IDLE) {
            if (switching_enabled) { t->state = DD_ACTIVE; return DD_START; }
            t->state = DD_SUPPRESSED;            /* a stream was already running: leave it alone */
        }
        return DD_NOTHING;
    }
    if ((uint32_t)(now_ms - t->last_seen_ms) > t->end_debounce_ms) {
        if (t->state == DD_ACTIVE) { t->state = DD_IDLE; return DD_END; }
        if (t->state == DD_SUPPRESSED) t->state = DD_IDLE;
    }
    return DD_NOTHING;
}

void dd_tracker_abort(dd_tracker* t) {
    if (t->state == DD_ACTIVE) t->state = DD_SUPPRESSED;
}

/* ------------------------------------------------------------------------------------------ */

/* ------------------------------------------------------------------------------------------ */

#define DD_WS_VISIBLE        0x10000000u
#define DD_WS_EX_TOOLWINDOW  0x00000080u
#define DD_WS_EX_NOACTIVATE  0x08000000u

int dd_window_trackable(uint32_t style, uint32_t ex_style, int width, int height) {
    if (!(style & DD_WS_VISIBLE)) return 0;
    if (ex_style & (DD_WS_EX_TOOLWINDOW | DD_WS_EX_NOACTIVATE)) return 0;
    return width >= 60 && height >= 30;
}

int dd_placement_changed(int l1, int t1, int r1, int b1, int cmd1, int l2, int t2, int r2, int b2, int cmd2) {
    return l1 != l2 || t1 != t2 || r1 != r2 || b1 != b2 || cmd1 != cmd2;
}

/* ------------------------------------------------------------------------------------------ */

int dd_hex_equal(const char* a, const char* b) {
    if (!a || !b) return 0;
    for (; *a && *b; a++, b++) {
        char x = *a, y = *b;
        if (x >= 'A' && x <= 'Z') x = (char)(x + 32);
        if (y >= 'A' && y <= 'Z') y = (char)(y + 32);
        if (x != y) return 0;
    }
    return *a == 0 && *b == 0;
}

int dd_is_sha256_hex(const char* s) {
    size_t n = 0;
    if (!s) return 0;
    for (; s[n]; n++) {
        char c = s[n];
        int hex = (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F');
        if (!hex) return 0;
    }
    return n == 64;
}

/* A tiny append-only text builder with overflow tracking. */
typedef struct { char* p; size_t len, cap; int overflow; } tb;

static void tb_add(tb* b, const char* s, size_t n) {
    if (b->overflow || b->len + n + 1 > b->cap) { b->overflow = 1; return; }
    memcpy(b->p + b->len, s, n);
    b->len += n;
    b->p[b->len] = 0;
}
static void tb_adds(tb* b, const char* s) { tb_add(b, s, strlen(s)); }
static void tb_addf(tb* b, const char* fmt, int a, int c, int d) {
    char t[96];
    int n = snprintf(t, sizeof t, fmt, a, c, d);
    if (n > 0) tb_add(b, t, (size_t)n);
}
static void tb_add_escaped(tb* b, const char* s) {
    for (; *s; s++) {
        switch (*s) {
        case '&': tb_adds(b, "&amp;"); break;
        case '<': tb_adds(b, "&lt;"); break;
        case '>': tb_adds(b, "&gt;"); break;
        default: tb_add(b, s, 1);
        }
    }
}

/* Copy xml up to and including the opening tag, run `body` in place of the contents, then carry on
 * from the closing tag. Returns the position just after the replaced section, or NULL if absent. */
static const char* replace_section(tb* b, const char* xml, const char* open, const char* close, const char* body) {
    const char* o = strstr(xml, open);
    if (!o) return NULL;
    const char* contents = o + strlen(open);
    const char* c = strstr(contents, close);
    if (!c) return NULL;
    tb_add(b, xml, (size_t)(contents - xml));
    tb_adds(b, body);
    return c;   /* caller continues copying from the closing tag */
}

size_t dd_patch_vdd_settings(const char* xml, const char* gpu_name,
                             const dd_mode* modes, size_t mode_count,
                             const int* refresh_rates, size_t refresh_count,
                             int use_custom_edid, char* out, size_t out_cap) {
    if (!xml || !gpu_name || !out || out_cap < 64 || !modes || !refresh_rates) return 0;

    /* 1. build the three replacement bodies */
    char gpu[160] = "";
    { tb g = { gpu, 0, sizeof gpu, 0 }; tb_add_escaped(&g, gpu_name); if (g.overflow) return 0; }

    char rates[1024]; tb r = { rates, 0, sizeof rates, 0 };
    tb_adds(&r, "\n");
    for (size_t i = 0; i < refresh_count; i++) tb_addf(&r, "        <g_refresh_rate>%d</g_refresh_rate>\n", refresh_rates[i], 0, 0);
    tb_adds(&r, "    ");

    char res[4096]; tb rs = { res, 0, sizeof res, 0 };
    tb_adds(&rs, "\n");
    for (size_t i = 0; i < mode_count; i++) {
        tb_adds(&rs, "        <resolution>\n");
        tb_addf(&rs, "            <width>%d</width>\n", modes[i].w, 0, 0);
        tb_addf(&rs, "            <height>%d</height>\n", modes[i].h, 0, 0);
        tb_addf(&rs, "            <refresh_rate>%d</refresh_rate>\n", modes[i].hz, 0, 0);
        tb_adds(&rs, "        </resolution>\n");
    }
    tb_adds(&rs, "    ");
    if (r.overflow || rs.overflow) return 0;

    /* 2. walk the file once, swapping sections in document order: friendlyname, global, resolutions, CustomEdid */
    tb b = { out, 0, out_cap, 0 };
    out[0] = 0;
    const char* pos = xml;
    struct { const char* open; const char* close; const char* body; } sec[3] = {
        { "<friendlyname>", "</friendlyname>", gpu },
        { "<global>", "</global>", rates },
        { "<resolutions>", "</resolutions>", res },
    };
    for (int i = 0; i < 3; i++) {
        const char* next = replace_section(&b, pos, sec[i].open, sec[i].close, sec[i].body);
        if (!next) return 0;
        pos = next;
    }
    const char* tail = pos;
    if (use_custom_edid) {
        const char* flag = strstr(tail, "<CustomEdid>false</CustomEdid>");
        if (flag) {
            tb_add(&b, tail, (size_t)(flag - tail));
            tb_adds(&b, "<CustomEdid>true</CustomEdid>");
            tail = flag + strlen("<CustomEdid>false</CustomEdid>");
        }
    }
    tb_adds(&b, tail);
    return b.overflow ? 0 : b.len;
}

/* ------------------------------------------------------------------------------------------ */

int dd_build_edid(const char* monitor_name, int w, int h, int hz, uint8_t out[128]) {
    if (!monitor_name || !out || w < 640 || h < 480 || hz < 24 || hz > 240 || w > 4095 || h > 4095) return 0;
    size_t nlen = strlen(monitor_name);
    if (nlen == 0 || nlen > 13) return 0;
    memset(out, 0, 128);

    static const uint8_t header[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
    memcpy(out, header, 8);
    out[8] = 0x11; out[9] = 0x64;                  /* manufacturer "DKD" (three 5-bit letters) */
    out[10] = 0x01; out[11] = 0x00;                /* product code */
    out[12] = 0x01;                                /* serial number */
    out[16] = 1; out[17] = 36;                     /* week 1 of 2026 (year - 1990) */
    out[18] = 1; out[19] = 4;                      /* EDID 1.4 */
    out[20] = 0xA5;                                /* digital input, 8 bit, DisplayPort */
    out[21] = 0; out[22] = 0;                      /* physical size undefined */
    out[23] = 120;                                 /* gamma 2.2 */
    out[24] = 0x06;                                /* sRGB, preferred timing in the first descriptor */
    static const uint8_t chroma[10] = { 0xEE, 0x91, 0xA3, 0x54, 0x4C, 0x99, 0x26, 0x0F, 0x50, 0x54 };
    memcpy(out + 25, chroma, 10);
    for (int i = 38; i < 54; i += 2) { out[i] = 0x01; out[i + 1] = 0x01; }   /* standard timings: unused */

    /* descriptor 1: the preferred detailed timing (simple fixed blanking, enough for a virtual monitor) */
    int hblank = 160, vblank = 30;
    int htotal = w + hblank, vtotal = h + vblank;
    long pclk10k = ((long)htotal * vtotal * hz + 5000) / 10000;     /* units of 10 kHz */
    if (pclk10k < 1 || pclk10k > 65535) return 0;
    uint8_t* d = out + 54;
    d[0] = (uint8_t)(pclk10k & 0xFF); d[1] = (uint8_t)(pclk10k >> 8);
    d[2] = (uint8_t)(w & 0xFF); d[3] = (uint8_t)(hblank & 0xFF);
    d[4] = (uint8_t)(((w >> 8) << 4) | (hblank >> 8));
    d[5] = (uint8_t)(h & 0xFF); d[6] = (uint8_t)(vblank & 0xFF);
    d[7] = (uint8_t)(((h >> 8) << 4) | (vblank >> 8));
    d[8] = 48; d[9] = 32;                                          /* h sync offset / width */
    d[10] = (uint8_t)((3 << 4) | 5);                               /* v sync offset 3 / width 5 */
    d[11] = 0;
    d[17] = 0x1A;                                                  /* digital separate sync: +h, -v */

    /* descriptor 2: monitor range limits */
    uint8_t* r = out + 72;
    r[3] = 0xFD; r[5] = 24; r[6] = 240; r[7] = 30; r[8] = 255; r[9] = 60; r[10] = 0x00; r[11] = 0x0A;
    memset(r + 12, 0x20, 6);

    /* descriptor 3: monitor name */
    uint8_t* nm = out + 90;
    nm[3] = 0xFC;
    memset(nm + 5, 0x20, 13);
    memcpy(nm + 5, monitor_name, nlen);
    if (nlen < 13) nm[5 + nlen] = 0x0A;

    /* descriptor 4: unused */
    out[108 + 3] = 0x10;

    unsigned sum = 0;
    for (int i = 0; i < 127; i++) sum += out[i];
    out[127] = (uint8_t)((256 - (sum & 0xFF)) & 0xFF);
    return 1;
}

/* ------------------------------------------------------------------------------------------ */

void dd_options_default(dd_options* o) {
    memset(o, 0, sizeof *o);
    o->port = DD_DEFAULT_PORT;
}

static void copy_path(wchar_t* dst, const wchar_t* src) {
    size_t n = wcslen(src);
    if (n >= DD_PATH_MAX) n = DD_PATH_MAX - 1;
    wmemcpy(dst, src, n);
    dst[n] = 0;
}

void dd_options_parse(dd_options* o, int argc, wchar_t** argv) {
    for (int i = 1; i < argc; i++) {
        const wchar_t* a = argv[i];
        if (!a) continue;
        if (!wcscmp(a, L"--dry-run")) o->dry_run = 1;
        else if (!wcscmp(a, L"--restore")) o->restore_only = 1;
        else if (!wcscmp(a, L"--install-vdd")) o->install_vdd = 1;
        else if (!wcscmp(a, L"--uninstall-vdd")) o->uninstall_vdd = 1;
        else if (!wcscmp(a, L"--setup")) o->setup = 1;
        else if (!wcscmp(a, L"--vdd-package") && i + 1 < argc) copy_path(o->vdd_package, argv[++i]);
        else if (!wcscmp(a, L"--instance") && i + 1 < argc) {
            size_t n = wcslen(argv[++i]);
            if (n >= sizeof o->instance / sizeof o->instance[0]) n = sizeof o->instance / sizeof o->instance[0] - 1;
            wmemcpy(o->instance, argv[i], n);
            o->instance[n] = 0;
        }
        else if (!wcscmp(a, L"--port") && i + 1 < argc) {
            wchar_t* end = NULL;
            long p = wcstol(argv[++i], &end, 10);
            if (end && *end == 0 && p > 0 && p < 65536) o->port = (int)p;
        }
        else if (!wcscmp(a, L"--data-dir") && i + 1 < argc) copy_path(o->data_dir, argv[++i]);
        else if (!wcscmp(a, L"--steam-log") && i + 1 < argc) copy_path(o->steam_log, argv[++i]);
    }
}
