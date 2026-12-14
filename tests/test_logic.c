#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>

#include "test_harness.h"
#include "../src/logic.h"
#include "../src/hash.h"
#include "../src/vdd_manifest.h"

/* ---------------------------------------------------------------------- port matching */

static void test_port_matches_network_byte_order(void) {
    /* 27031 = 0x6997; Windows stores it byte-swapped in the low 16 bits */
    CHECK(dd_port_matches(0x9769, 27031));
    CHECK(!dd_port_matches(0x6997, 27031));          /* host order is not what Windows gives us */
    CHECK(!dd_port_matches(0x9769, 27036));
    CHECK(!dd_port_matches(0, 27031));
}

static void test_port_matches_ignores_high_bits(void) {
    CHECK(dd_port_matches(0xABCD9769u, 27031));
    CHECK(dd_port_matches(0xFFFF9769u, 27031));
}

static void test_port_matches_other_ports(void) {
    CHECK(dd_port_matches(0x5000, 80));
    CHECK(dd_port_matches(0xBB01, 443));
    CHECK(dd_port_matches(0xFFFF, 65535));
}

/* ---------------------------------------------------------------------- epoch maths */

static void test_epoch_known_values(void) {
    CHECK_EQ_INT(dd_epoch_from_civil(1970, 1, 1, 0, 0, 0), 0);
    CHECK_EQ_INT(dd_epoch_from_civil(2000, 3, 1, 0, 0, 0), 951868800LL);
    CHECK_EQ_INT(dd_epoch_from_civil(2024, 2, 29, 12, 0, 0), 1709208000LL);
}

static void test_epoch_differences(void) {
    int64_t a = dd_epoch_from_civil(2026, 12, 14, 15, 4, 25);
    CHECK_EQ_INT(dd_epoch_from_civil(2026, 12, 14, 15, 4, 55) - a, 30);
    CHECK_EQ_INT(dd_epoch_from_civil(2026, 12, 14, 16, 4, 25) - a, 3600);
    CHECK_EQ_INT(dd_epoch_from_civil(2026, 12, 15, 15, 4, 25) - a, 86400);
}

static void test_epoch_leap_years(void) {
    CHECK_EQ_INT(dd_epoch_from_civil(2096, 3, 1, 0, 0, 0) - dd_epoch_from_civil(2096, 2, 28, 0, 0, 0), 2 * 86400);  /* leap */
    CHECK_EQ_INT(dd_epoch_from_civil(2100, 3, 1, 0, 0, 0) - dd_epoch_from_civil(2100, 2, 28, 0, 0, 0), 86400);      /* century, not leap */
    CHECK_EQ_INT(dd_epoch_from_civil(2000, 3, 1, 0, 0, 0) - dd_epoch_from_civil(2000, 2, 28, 0, 0, 0), 2 * 86400);  /* every 400, leap */
}

static void test_epoch_across_midnight_and_year(void) {
    CHECK_EQ_INT(dd_epoch_from_civil(2027, 1, 1, 0, 0, 0) - dd_epoch_from_civil(2026, 12, 31, 23, 59, 59), 1);
}

/* ---------------------------------------------------------------------- Steam log parsing */

#define LOGLINE "[2026-12-14 15:04:25][4115.325691] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS\n"

static int parse(const char* text, int now_h, int now_m, int now_s, int* w, int* h) {
    return dd_parse_client_resolution(text, strlen(text), dd_epoch_from_civil(2026, 12, 14, now_h, now_m, now_s), DD_LOG_MAX_AGE_SECONDS, w, h);
}

static void test_parse_fresh_line(void) {
    int w = 0, h = 0;
    CHECK(parse(LOGLINE, 15, 4, 30, &w, &h));
    CHECK_EQ_INT(w, 1280);
    CHECK_EQ_INT(h, 800);
}

static void test_parse_rejects_stale_line(void) {
    int w = 0, h = 0;
    CHECK(!parse(LOGLINE, 15, 5, 0, &w, &h));         /* 35 s old */
    CHECK(parse(LOGLINE, 15, 4, 45, &w, &h));         /* exactly 20 s old is still fine */
    CHECK(!parse(LOGLINE, 15, 4, 46, &w, &h));        /* 21 s */
}

static void test_parse_takes_newest_of_several(void) {
    const char* text =
        "[2026-12-14 15:00:00][1.0] Client resolution: 1920x1080, maximum capture: 1920x1080 60.00 FPS\n"
        "[2026-12-14 15:00:01][1.1] something else\n"
        "[2026-12-14 15:04:25][2.0] Client resolution: 1280x800, maximum capture: 1280x800 59.00 FPS\n"
        "[2026-12-14 15:04:26][2.1] more noise\n";
    int w = 0, h = 0;
    CHECK(parse(text, 15, 4, 30, &w, &h));
    CHECK_EQ_INT(w, 1280);
    CHECK_EQ_INT(h, 800);
}

static void test_parse_other_resolutions(void) {
    int w = 0, h = 0;
    CHECK(parse("[2026-12-14 15:04:25][1.0] Client resolution: 3840x2160, maximum capture: 3840x2160 60.00 FPS\n", 15, 4, 26, &w, &h));
    CHECK_EQ_INT(w, 3840);
    CHECK_EQ_INT(h, 2160);
}

static void test_parse_handles_crlf_and_surrounding_text(void) {
    const char* text = "garbage line\r\n[2026-12-14 15:04:25][1.0] Client resolution: 1280x800, x\r\nmore\r\n";
    int w = 0, h = 0;
    CHECK(parse(text, 15, 4, 26, &w, &h));
    CHECK_EQ_INT(w, 1280);
}

static void test_parse_future_timestamp_within_window(void) {
    int w = 0, h = 0;
    CHECK(parse(LOGLINE, 15, 4, 20, &w, &h));         /* clock a few seconds behind the log */
}

static void test_parse_no_key(void) {
    int w = 7, h = 7;
    CHECK(!parse("[2026-12-14 15:04:25][1.0] nothing to see here\n", 15, 4, 26, &w, &h));
    CHECK_EQ_INT(w, 7);                               /* outputs untouched on failure */
    CHECK(!parse("", 15, 4, 26, &w, &h));
}

static void test_parse_bad_timestamp(void) {
    int w = 0, h = 0;
    CHECK(!parse("no stamp here Client resolution: 1280x800\n", 15, 4, 26, &w, &h));
    CHECK(!parse("[not-a-date] Client resolution: 1280x800\n", 15, 4, 26, &w, &h));
}

static void test_parse_bad_resolution(void) {
    int w = 0, h = 0;
    CHECK(!parse("[2026-12-14 15:04:25][1.0] Client resolution: axb\n", 15, 4, 26, &w, &h));
    CHECK(!parse("[2026-12-14 15:04:25][1.0] Client resolution: 0x0\n", 15, 4, 26, &w, &h));
    CHECK(!parse("[2026-12-14 15:04:25][1.0] Client resolution: 1280\n", 15, 4, 26, &w, &h));
    CHECK(!parse("[2026-12-14 15:04:25][1.0] Client resolution: -5x800\n", 15, 4, 26, &w, &h));
}

static void test_parse_truncated_buffer(void) {
    int w = 0, h = 0;
    const char* text = "[2026-12-14 15:04:25][1.0] Client resolution: 12";   /* cut off mid-number */
    CHECK(!dd_parse_client_resolution(text, strlen(text), dd_epoch_from_civil(2026, 12, 14, 15, 4, 26), 20, &w, &h));
    CHECK(!dd_parse_client_resolution(text, 5, dd_epoch_from_civil(2026, 12, 14, 15, 4, 26), 20, &w, &h));
}

static void test_parse_null_arguments(void) {
    int w, h;
    CHECK(!dd_parse_client_resolution(NULL, 10, 0, 20, &w, &h));
    CHECK(!dd_parse_client_resolution(LOGLINE, strlen(LOGLINE), 0, 20, NULL, &h));
    CHECK(!dd_parse_client_resolution(LOGLINE, strlen(LOGLINE), 0, 20, &w, NULL));
}

static void test_parse_does_not_read_past_length(void) {
    /* the buffer continues with a valid line, but we only declare the first part */
    const char* text = "[2026-12-14 15:04:25][1.0] Client res" "olution: 1280x800\n";
    int w = 0, h = 0;
    CHECK(!dd_parse_client_resolution(text, 20, dd_epoch_from_civil(2026, 12, 14, 15, 4, 26), 20, &w, &h));
}

static void test_parse_long_prefix_line(void) {
    char text[600];
    memset(text, 'x', 400);
    strcpy(text + 400, "[2026-12-14 15:04:25] Client resolution: 1280x800\n");
    int w = 0, h = 0;
    CHECK(!parse(text, 15, 4, 26, &w, &h));           /* stamp isn't at the start of its line */
}

/* ---------------------------------------------------------------------- display mode choice */

static void test_pick_mode_exact(void) {
    dd_mode m[] = { { 1280, 720, 60 }, { 1280, 800, 60 }, { 1920, 1080, 60 } }, out;
    CHECK(dd_pick_mode(m, 3, 1280, 800, &out));
    CHECK_EQ_INT(out.w, 1280); CHECK_EQ_INT(out.h, 800); CHECK_EQ_INT(out.hz, 60);
}

static void test_pick_mode_prefers_60hz(void) {
    dd_mode m[] = { { 1280, 800, 120 }, { 1280, 800, 90 }, { 1280, 800, 60 } }, out;
    CHECK(dd_pick_mode(m, 3, 1280, 800, &out));
    CHECK_EQ_INT(out.hz, 60);
}

static void test_pick_mode_takes_other_refresh_if_only_option(void) {
    dd_mode m[] = { { 1280, 800, 90 }, { 1920, 1080, 60 } }, out;
    CHECK(dd_pick_mode(m, 2, 1280, 800, &out));
    CHECK_EQ_INT(out.w, 1280); CHECK_EQ_INT(out.hz, 90);
}

static void test_pick_mode_nearest_size(void) {
    dd_mode m[] = { { 1280, 720, 60 }, { 1280, 800, 60 }, { 1920, 1080, 60 } }, out;
    CHECK(dd_pick_mode(m, 3, 1366, 768, &out));
    CHECK_EQ_INT(out.w, 1280); CHECK_EQ_INT(out.h, 800);
    CHECK(dd_pick_mode(m, 3, 3840, 2160, &out));
    CHECK_EQ_INT(out.w, 1920); CHECK_EQ_INT(out.h, 1080);
    CHECK(dd_pick_mode(m, 3, 640, 480, &out));
    CHECK_EQ_INT(out.w, 1280); CHECK_EQ_INT(out.h, 720);
}

static void test_pick_mode_empty_list(void) {
    dd_mode out = { 1, 2, 3 };
    CHECK(!dd_pick_mode(NULL, 0, 1280, 800, &out));
    CHECK_EQ_INT(out.w, 1);                           /* untouched */
}

static void test_pick_mode_single_entry(void) {
    dd_mode m[] = { { 800, 600, 75 } }, out;
    CHECK(dd_pick_mode(m, 1, 3840, 2160, &out));
    CHECK_EQ_INT(out.w, 800);
}

/* ---------------------------------------------------------------------- stream tracker */

static void test_tracker_starts_on_signal(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 100, 1), DD_NOTHING);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 350, 1), DD_START);
    CHECK_EQ_INT(t.state, DD_ACTIVE);
}

static void test_tracker_start_only_once(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 100, 1), DD_START);
    for (uint32_t now = 350; now < 5000; now += 250) CHECK_EQ_INT(dd_tracker_update(&t, 1, now, 1), DD_NOTHING);
}

static void test_tracker_ends_after_debounce(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    dd_tracker_update(&t, 1, 1000, 1);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 1250, 1), DD_NOTHING);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 2500, 1), DD_NOTHING);   /* exactly 1500 ms is not yet "longer than" */
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 2501, 1), DD_END);
    CHECK_EQ_INT(t.state, DD_IDLE);
}

static void test_tracker_flapping_signal_does_not_end(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    dd_tracker_update(&t, 1, 0, 1);
    for (uint32_t now = 250; now < 20000; now += 250) {
        int sig = (now / 1000) % 2;                    /* gone for up to a second, then back */
        CHECK_EQ_INT(dd_tracker_update(&t, sig, now, 1), DD_NOTHING);
    }
    CHECK_EQ_INT(t.state, DD_ACTIVE);
}

static void test_tracker_second_stream_after_first(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 0, 1), DD_START);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 2000, 1), DD_END);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 5000, 1), DD_START);
}

static void test_tracker_disabled_never_starts(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 0, 0), DD_NOTHING);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 250, 0), DD_NOTHING);
    CHECK_EQ_INT(t.state, DD_SUPPRESSED);
}

static void test_tracker_enabling_mid_stream_does_not_start(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    dd_tracker_update(&t, 1, 0, 0);                    /* stream already running, switching off */
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 250, 1), DD_NOTHING);     /* user turns it on mid-game: leave it */
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 5000, 1), DD_NOTHING);    /* stream ends: back to idle without an END */
    CHECK_EQ_INT(t.state, DD_IDLE);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 6000, 1), DD_START);      /* the next stream works */
}

static void test_tracker_switching_turned_off_mid_stream_still_ends(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    dd_tracker_update(&t, 1, 0, 1);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 250, 0), DD_NOTHING);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 3000, 0), DD_END);        /* we must still put the monitors back */
}

static void test_tracker_abort_suppresses_until_stream_ends(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 0, 1), DD_START);
    dd_tracker_abort(&t);
    for (uint32_t now = 250; now < 4000; now += 250) CHECK_EQ_INT(dd_tracker_update(&t, 1, now, 1), DD_NOTHING);   /* no retry storm */
    CHECK_EQ_INT(dd_tracker_update(&t, 0, 6000, 1), DD_NOTHING);   /* no END for a stream we never switched */
    CHECK_EQ_INT(t.state, DD_IDLE);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 7000, 1), DD_START);
}

static void test_tracker_abort_when_idle_is_harmless(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    dd_tracker_abort(&t);
    CHECK_EQ_INT(t.state, DD_IDLE);
    CHECK_EQ_INT(dd_tracker_update(&t, 1, 100, 1), DD_START);
}

static void test_tracker_millisecond_counter_wraps(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    uint32_t near_wrap = 0xFFFFFF00u;
    CHECK_EQ_INT(dd_tracker_update(&t, 1, near_wrap, 1), DD_START);
    CHECK_EQ_INT(dd_tracker_update(&t, 0, near_wrap + 1000u, 1), DD_NOTHING);   /* wraps past zero inside the debounce */
    CHECK_EQ_INT(dd_tracker_update(&t, 0, near_wrap + 2000u, 1), DD_END);
}

static void test_tracker_idle_without_signal_stays_idle(void) {
    dd_tracker t; dd_tracker_init(&t, 1500);
    for (uint32_t now = 0; now < 100000; now += 250) CHECK_EQ_INT(dd_tracker_update(&t, 0, now, 1), DD_NOTHING);
    CHECK_EQ_INT(t.state, DD_IDLE);
}

/* ---------------------------------------------------------------------- window tracking */

static void test_window_trackable_normal_window(void) {
    CHECK(dd_window_trackable(0x10000000u, 0, 800, 600));            /* visible, plain */
    CHECK(dd_window_trackable(0x10CF0000u, 0x100u, 1280, 720));      /* typical overlapped window with extras */
}

static void test_window_trackable_rejects_hidden(void) {
    CHECK(!dd_window_trackable(0x00000000u, 0, 800, 600));
}

static void test_window_trackable_rejects_tool_and_noactivate(void) {
    CHECK(!dd_window_trackable(0x10000000u, 0x00000080u, 800, 600)); /* WS_EX_TOOLWINDOW */
    CHECK(!dd_window_trackable(0x10000000u, 0x08000000u, 800, 600)); /* WS_EX_NOACTIVATE */
    CHECK(!dd_window_trackable(0x10000000u, 0x08000080u, 800, 600)); /* both */
}

static void test_window_trackable_rejects_tiny(void) {
    CHECK(!dd_window_trackable(0x10000000u, 0, 59, 600));
    CHECK(!dd_window_trackable(0x10000000u, 0, 800, 29));
    CHECK(dd_window_trackable(0x10000000u, 0, 60, 30));              /* exactly at the limit */
    CHECK(!dd_window_trackable(0x10000000u, 0, 0, 0));
    CHECK(!dd_window_trackable(0x10000000u, 0, -5, 600));
}

static void test_placement_changed(void) {
    CHECK(!dd_placement_changed(10, 20, 810, 620, 1, 10, 20, 810, 620, 1));
    CHECK(dd_placement_changed(10, 20, 810, 620, 1, 11, 20, 810, 620, 1));    /* left */
    CHECK(dd_placement_changed(10, 20, 810, 620, 1, 10, 21, 810, 620, 1));    /* top */
    CHECK(dd_placement_changed(10, 20, 810, 620, 1, 10, 20, 811, 620, 1));    /* right */
    CHECK(dd_placement_changed(10, 20, 810, 620, 1, 10, 20, 810, 621, 1));    /* bottom */
    CHECK(dd_placement_changed(10, 20, 810, 620, 1, 10, 20, 810, 620, 3));    /* maximized vs normal */
}

/* ---------------------------------------------------------------------- hex + hashing */

static void test_hex_equal(void) {
    CHECK(dd_hex_equal("abcdef", "ABCDEF"));
    CHECK(dd_hex_equal("", ""));
    CHECK(!dd_hex_equal("abc", "abd"));
    CHECK(!dd_hex_equal("abc", "abcd"));
    CHECK(!dd_hex_equal("abcd", "abc"));
    CHECK(!dd_hex_equal(NULL, "a"));
    CHECK(!dd_hex_equal("a", NULL));
}

static void test_is_sha256_hex(void) {
    CHECK(dd_is_sha256_hex("9238068c6288e05445381e7bfb111d71e1a554d44f5f9293d5156d181c83c066"));
    CHECK(dd_is_sha256_hex("9238068C6288E05445381E7BFB111D71E1A554D44F5F9293D5156D181C83C066"));
    CHECK(!dd_is_sha256_hex("9238068c"));
    CHECK(!dd_is_sha256_hex("g238068c6288e05445381e7bfb111d71e1a554d44f5f9293d5156d181c83c066"));
    CHECK(!dd_is_sha256_hex("9238068c6288e05445381e7bfb111d71e1a554d44f5f9293d5156d181c83c0660"));
    CHECK(!dd_is_sha256_hex(NULL));
}

static void test_manifest_checksum_is_well_formed(void) {
    CHECK(dd_is_sha256_hex(VDD_SHA256));
    CHECK(VDD_SIZE > 1000UL && VDD_SIZE < 10000000UL);
}

static void test_sha256_known_vectors(void) {
    char h[65];
    CHECK(dd_sha256_hex("abc", 3, h));
    CHECK_EQ_STR(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(dd_sha256_hex("", 0, h));
    CHECK_EQ_STR(h, "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(dd_sha256_hex("The quick brown fox jumps over the lazy dog", 43, h));
    CHECK_EQ_STR(h, "d7a8fbb307d7809469ca9abcb0082e4f8d5651e46d3cdb762d02d0bf37c9e592");
}

static void test_sha256_file(void) {
    wchar_t path[260];
    char h[65];
    swprintf(path, 260, L"%ls", L"build\\sha_test.tmp");
    FILE* f = _wfopen(path, L"wb");
    CHECK(f != NULL);
    if (!f) return;
    fwrite("abc", 1, 3, f);
    fclose(f);
    CHECK(dd_sha256_file_hex(path, h));
    CHECK_EQ_STR(h, "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    _wremove(path);
    CHECK(!dd_sha256_file_hex(L"build\\does-not-exist.tmp", h));
}

/* ---------------------------------------------------------------------- driver settings patching */

static char* read_fixture(void) {
    FILE* f = fopen("tests/integration/fixtures/vdd_settings.original.xml", "rb");
    if (!f) return NULL;
    static char buf[65536];
    size_t n = fread(buf, 1, sizeof buf - 1, f);
    fclose(f);
    buf[n] = 0;
    return buf;
}

static int count(const char* hay, const char* needle) {
    int c = 0;
    for (const char* p = hay; (p = strstr(p, needle)) != NULL; p += strlen(needle)) c++;
    return c;
}

static const dd_mode kTestModes[] = { { 1280, 800, 60 }, { 1920, 1080, 60 }, { 3840, 2160, 60 } };
static const int kTestRates[] = { 60, 90 };

static void test_patch_settings_replaces_sections(void) {
    char* xml = read_fixture();
    CHECK(xml != NULL);
    if (!xml) return;
    static char out[65536];
    size_t n = dd_patch_vdd_settings(xml, "NVIDIA GeForce RTX 4070 Ti", kTestModes, 3, kTestRates, 2, 0, out, sizeof out);
    CHECK(n > 0);
    CHECK_EQ_INT(strlen(out), n);
    CHECK(strstr(out, "<friendlyname>NVIDIA GeForce RTX 4070 Ti</friendlyname>") != NULL);
    CHECK_EQ_INT(count(out, "<resolution>"), 3);
    CHECK_EQ_INT(count(out, "<g_refresh_rate>"), 2);
    CHECK(strstr(out, "<width>1280</width>") != NULL);
    CHECK(strstr(out, "<height>800</height>") != NULL);
    CHECK(strstr(out, "<g_refresh_rate>90</g_refresh_rate>") != NULL);
    CHECK(strstr(out, "<g_refresh_rate>240</g_refresh_rate>") == NULL);    /* the shipped rates are gone */
}

static void test_patch_settings_keeps_everything_else(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    static char out[65536];
    CHECK(dd_patch_vdd_settings(xml, "GPU", kTestModes, 3, kTestRates, 2, 0, out, sizeof out) > 0);
    CHECK(strstr(out, "<HardwareCursor>true</HardwareCursor>") != NULL);
    CHECK(strstr(out, "<hdr_advanced>") != NULL);
    CHECK(strstr(out, "<monitors>") != NULL);
    CHECK(strstr(out, "<CustomEdid>false</CustomEdid>") != NULL);          /* untouched unless asked */
    CHECK(strstr(out, "</vdd_settings>") != NULL);
}

static void test_patch_settings_custom_edid_switch(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    static char out[65536];
    CHECK(dd_patch_vdd_settings(xml, "GPU", kTestModes, 3, kTestRates, 2, 1, out, sizeof out) > 0);
    CHECK(strstr(out, "<CustomEdid>true</CustomEdid>") != NULL);
    CHECK(strstr(out, "<CustomEdid>false</CustomEdid>") == NULL);
}

static void test_patch_settings_escapes_gpu_name(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    static char out[65536];
    CHECK(dd_patch_vdd_settings(xml, "A&B <Card>", kTestModes, 3, kTestRates, 2, 0, out, sizeof out) > 0);
    CHECK(strstr(out, "<friendlyname>A&amp;B &lt;Card&gt;</friendlyname>") != NULL);
}

static void test_patch_settings_output_too_small(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    char small[256];
    CHECK_EQ_INT(dd_patch_vdd_settings(xml, "GPU", kTestModes, 3, kTestRates, 2, 0, small, sizeof small), 0);
}

static void test_patch_settings_rejects_unexpected_xml(void) {
    static char out[4096];
    CHECK_EQ_INT(dd_patch_vdd_settings("<nothing/>", "GPU", kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);
    CHECK_EQ_INT(dd_patch_vdd_settings("<gpu><friendlyname>x</friendlyname></gpu>", "GPU", kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);   /* no <global> */
    CHECK_EQ_INT(dd_patch_vdd_settings(NULL, "GPU", kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);
    CHECK_EQ_INT(dd_patch_vdd_settings("<a/>", NULL, kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);
}

static void test_patch_settings_unterminated_section(void) {
    static char out[4096];
    CHECK_EQ_INT(dd_patch_vdd_settings("<friendlyname>x", "GPU", kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);
}

static void test_patch_settings_is_idempotent(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    static char once[65536], twice[65536];
    CHECK(dd_patch_vdd_settings(xml, "GPU", kTestModes, 3, kTestRates, 2, 1, once, sizeof once) > 0);
    CHECK(dd_patch_vdd_settings(once, "GPU", kTestModes, 3, kTestRates, 2, 1, twice, sizeof twice) > 0);
    CHECK_EQ_STR(once, twice);
}

static void test_patch_settings_gpu_name_too_long(void) {
    char* xml = read_fixture();
    if (!xml) { CHECK(0); return; }
    static char out[65536], gpu[400];
    memset(gpu, 'G', sizeof gpu - 1);
    gpu[sizeof gpu - 1] = 0;
    CHECK_EQ_INT(dd_patch_vdd_settings(xml, gpu, kTestModes, 3, kTestRates, 2, 0, out, sizeof out), 0);
}

/* ---------------------------------------------------------------------- EDID */

static int edid_checksum_ok(const uint8_t* e) {
    unsigned s = 0;
    for (int i = 0; i < 128; i++) s += e[i];
    return (s & 0xFF) == 0;
}

static void test_edid_header_and_checksum(void) {
    uint8_t e[128];
    CHECK(dd_build_edid("DeckDisplay", 1280, 800, 60, e));
    static const uint8_t header[8] = { 0, 255, 255, 255, 255, 255, 255, 0 };
    CHECK(memcmp(e, header, 8) == 0);
    CHECK(edid_checksum_ok(e));
    CHECK_EQ_INT(e[18], 1);
    CHECK_EQ_INT(e[19], 4);
    CHECK_EQ_INT(e[126], 0);                           /* no extension blocks */
}

static void test_edid_monitor_name_descriptor(void) {
    uint8_t e[128];
    CHECK(dd_build_edid("DeckDisplay", 1280, 800, 60, e));
    const uint8_t* d = e + 90;
    CHECK_EQ_INT(d[0], 0); CHECK_EQ_INT(d[1], 0); CHECK_EQ_INT(d[2], 0);
    CHECK_EQ_INT(d[3], 0xFC);
    CHECK(memcmp(d + 5, "DeckDisplay", 11) == 0);
    CHECK_EQ_INT(d[16], 0x0A);                         /* newline terminator after the name */
}

static void test_edid_name_exactly_13_characters(void) {
    uint8_t e[128];
    CHECK(dd_build_edid("ABCDEFGHIJKLM", 1280, 800, 60, e));
    CHECK(memcmp(e + 90 + 5, "ABCDEFGHIJKLM", 13) == 0);
    CHECK(edid_checksum_ok(e));
}

static void test_edid_preferred_timing_decodes_back(void) {
    uint8_t e[128];
    static const int sizes[][2] = { { 1280, 800 }, { 1920, 1080 }, { 3840, 2160 }, { 640, 480 }, { 2560, 1600 } };
    for (int i = 0; i < 5; i++) {
        CHECK(dd_build_edid("DeckDisplay", sizes[i][0], sizes[i][1], 60, e));
        const uint8_t* d = e + 54;
        int hactive = d[2] | ((d[4] >> 4) << 8);
        int vactive = d[5] | ((d[7] >> 4) << 8);
        CHECK_EQ_INT(hactive, sizes[i][0]);
        CHECK_EQ_INT(vactive, sizes[i][1]);
        CHECK((d[0] | (d[1] << 8)) > 0);               /* non-zero pixel clock */
        CHECK(edid_checksum_ok(e));
    }
}

static void test_edid_rejects_bad_arguments(void) {
    uint8_t e[128];
    CHECK(!dd_build_edid(NULL, 1280, 800, 60, e));
    CHECK(!dd_build_edid("DeckDisplay", 1280, 800, 60, NULL));
    CHECK(!dd_build_edid("", 1280, 800, 60, e));
    CHECK(!dd_build_edid("ABCDEFGHIJKLMN", 1280, 800, 60, e));   /* 14 characters */
    CHECK(!dd_build_edid("DeckDisplay", 100, 800, 60, e));
    CHECK(!dd_build_edid("DeckDisplay", 1280, 100, 60, e));
    CHECK(!dd_build_edid("DeckDisplay", 1280, 800, 10, e));
    CHECK(!dd_build_edid("DeckDisplay", 1280, 800, 500, e));
    CHECK(!dd_build_edid("DeckDisplay", 5000, 800, 60, e));
}

static void test_edid_pixel_clock_overflow_is_refused(void) {
    uint8_t e[128];
    CHECK(!dd_build_edid("DeckDisplay", 4095, 4095, 240, e));    /* would not fit the 16-bit field */
}

/* ---------------------------------------------------------------------- command line */

static dd_options parse_args(int argc, wchar_t** argv) {
    dd_options o;
    dd_options_default(&o);
    dd_options_parse(&o, argc, argv);
    return o;
}

static void test_options_defaults(void) {
    wchar_t* argv[] = { L"DeckDisplay.exe" };
    dd_options o = parse_args(1, argv);
    CHECK(!o.dry_run); CHECK(!o.restore_only); CHECK(!o.install_vdd); CHECK(!o.uninstall_vdd); CHECK(!o.setup);
    CHECK_EQ_INT(o.port, 27031);
    CHECK_EQ_INT(o.data_dir[0], 0);
    CHECK_EQ_INT(o.steam_log[0], 0);
    CHECK_EQ_INT(o.vdd_package[0], 0);
}

static void test_options_flags(void) {
    wchar_t* argv[] = { L"x.exe", L"--dry-run", L"--restore", L"--install-vdd", L"--uninstall-vdd", L"--setup" };
    dd_options o = parse_args(6, argv);
    CHECK(o.dry_run); CHECK(o.restore_only); CHECK(o.install_vdd); CHECK(o.uninstall_vdd); CHECK(o.setup);
}

static void test_options_values(void) {
    wchar_t* argv[] = { L"x.exe", L"--port", L"27999", L"--data-dir", L"C:\\tmp\\dd", L"--steam-log", L"C:\\s\\log.txt", L"--vdd-package", L"D:\\vdd.zip", L"--instance", L"test-1" };
    dd_options o = parse_args(11, argv);
    CHECK_EQ_INT(o.port, 27999);
    CHECK(wcscmp(o.instance, L"test-1") == 0);
    CHECK(wcscmp(o.data_dir, L"C:\\tmp\\dd") == 0);
    CHECK(wcscmp(o.steam_log, L"C:\\s\\log.txt") == 0);
    CHECK(wcscmp(o.vdd_package, L"D:\\vdd.zip") == 0);
}

static void test_options_bad_port_keeps_default(void) {
    wchar_t* a1[] = { L"x", L"--port", L"abc" };
    wchar_t* a2[] = { L"x", L"--port", L"0" };
    wchar_t* a3[] = { L"x", L"--port", L"70000" };
    wchar_t* a4[] = { L"x", L"--port", L"-5" };
    wchar_t* a5[] = { L"x", L"--port", L"123abc" };
    CHECK_EQ_INT(parse_args(3, a1).port, 27031);
    CHECK_EQ_INT(parse_args(3, a2).port, 27031);
    CHECK_EQ_INT(parse_args(3, a3).port, 27031);
    CHECK_EQ_INT(parse_args(3, a4).port, 27031);
    CHECK_EQ_INT(parse_args(3, a5).port, 27031);
}

static void test_options_missing_value_is_ignored(void) {
    wchar_t* argv[] = { L"x", L"--dry-run", L"--port" };
    dd_options o = parse_args(3, argv);
    CHECK(o.dry_run);
    CHECK_EQ_INT(o.port, 27031);
}

static void test_options_unknown_arguments_ignored(void) {
    wchar_t* argv[] = { L"x", L"--nope", L"banana", L"--dry-run" };
    dd_options o = parse_args(4, argv);
    CHECK(o.dry_run);
}

static void test_options_long_path_is_truncated_safely(void) {
    wchar_t longpath[600];
    for (int i = 0; i < 599; i++) longpath[i] = L'a';
    longpath[599] = 0;
    wchar_t* argv[] = { L"x", L"--data-dir", longpath };
    dd_options o = parse_args(3, argv);
    CHECK_EQ_INT(wcslen(o.data_dir), DD_PATH_MAX - 1);
}

static void test_options_program_name_is_never_parsed(void) {
    wchar_t* argv[] = { L"--dry-run" };                /* argv[0] */
    dd_options o = parse_args(1, argv);
    CHECK(!o.dry_run);
}

static void test_options_null_entries_skipped(void) {
    wchar_t* argv[] = { L"x", NULL, L"--dry-run" };
    dd_options o = parse_args(3, argv);
    CHECK(o.dry_run);
}

/* ---------------------------------------------------------------------- */

int main(void) {
    printf("DeckDisplay unit tests\n\nport matching\n");
    RUN_TEST(test_port_matches_network_byte_order);
    RUN_TEST(test_port_matches_ignores_high_bits);
    RUN_TEST(test_port_matches_other_ports);

    printf("\nepoch maths\n");
    RUN_TEST(test_epoch_known_values);
    RUN_TEST(test_epoch_differences);
    RUN_TEST(test_epoch_leap_years);
    RUN_TEST(test_epoch_across_midnight_and_year);

    printf("\nSteam log parsing\n");
    RUN_TEST(test_parse_fresh_line);
    RUN_TEST(test_parse_rejects_stale_line);
    RUN_TEST(test_parse_takes_newest_of_several);
    RUN_TEST(test_parse_other_resolutions);
    RUN_TEST(test_parse_handles_crlf_and_surrounding_text);
    RUN_TEST(test_parse_future_timestamp_within_window);
    RUN_TEST(test_parse_no_key);
    RUN_TEST(test_parse_bad_timestamp);
    RUN_TEST(test_parse_bad_resolution);
    RUN_TEST(test_parse_truncated_buffer);
    RUN_TEST(test_parse_null_arguments);
    RUN_TEST(test_parse_does_not_read_past_length);
    RUN_TEST(test_parse_long_prefix_line);

    printf("\ndisplay mode choice\n");
    RUN_TEST(test_pick_mode_exact);
    RUN_TEST(test_pick_mode_prefers_60hz);
    RUN_TEST(test_pick_mode_takes_other_refresh_if_only_option);
    RUN_TEST(test_pick_mode_nearest_size);
    RUN_TEST(test_pick_mode_empty_list);
    RUN_TEST(test_pick_mode_single_entry);

    printf("\nstream tracker\n");
    RUN_TEST(test_tracker_starts_on_signal);
    RUN_TEST(test_tracker_start_only_once);
    RUN_TEST(test_tracker_ends_after_debounce);
    RUN_TEST(test_tracker_flapping_signal_does_not_end);
    RUN_TEST(test_tracker_second_stream_after_first);
    RUN_TEST(test_tracker_disabled_never_starts);
    RUN_TEST(test_tracker_enabling_mid_stream_does_not_start);
    RUN_TEST(test_tracker_switching_turned_off_mid_stream_still_ends);
    RUN_TEST(test_tracker_abort_suppresses_until_stream_ends);
    RUN_TEST(test_tracker_abort_when_idle_is_harmless);
    RUN_TEST(test_tracker_millisecond_counter_wraps);
    RUN_TEST(test_tracker_idle_without_signal_stays_idle);

    printf("\nwindow tracking\n");
    RUN_TEST(test_window_trackable_normal_window);
    RUN_TEST(test_window_trackable_rejects_hidden);
    RUN_TEST(test_window_trackable_rejects_tool_and_noactivate);
    RUN_TEST(test_window_trackable_rejects_tiny);
    RUN_TEST(test_placement_changed);

    printf("\nhex and hashing\n");
    RUN_TEST(test_hex_equal);
    RUN_TEST(test_is_sha256_hex);
    RUN_TEST(test_manifest_checksum_is_well_formed);
    RUN_TEST(test_sha256_known_vectors);
    RUN_TEST(test_sha256_file);

    printf("\ndriver settings patching\n");
    RUN_TEST(test_patch_settings_replaces_sections);
    RUN_TEST(test_patch_settings_keeps_everything_else);
    RUN_TEST(test_patch_settings_custom_edid_switch);
    RUN_TEST(test_patch_settings_escapes_gpu_name);
    RUN_TEST(test_patch_settings_output_too_small);
    RUN_TEST(test_patch_settings_rejects_unexpected_xml);
    RUN_TEST(test_patch_settings_unterminated_section);
    RUN_TEST(test_patch_settings_is_idempotent);
    RUN_TEST(test_patch_settings_gpu_name_too_long);

    printf("\nEDID (monitor name)\n");
    RUN_TEST(test_edid_header_and_checksum);
    RUN_TEST(test_edid_monitor_name_descriptor);
    RUN_TEST(test_edid_name_exactly_13_characters);
    RUN_TEST(test_edid_preferred_timing_decodes_back);
    RUN_TEST(test_edid_rejects_bad_arguments);
    RUN_TEST(test_edid_pixel_clock_overflow_is_refused);

    printf("\ncommand line\n");
    RUN_TEST(test_options_defaults);
    RUN_TEST(test_options_flags);
    RUN_TEST(test_options_values);
    RUN_TEST(test_options_bad_port_keeps_default);
    RUN_TEST(test_options_missing_value_is_ignored);
    RUN_TEST(test_options_unknown_arguments_ignored);
    RUN_TEST(test_options_long_path_is_truncated_safely);
    RUN_TEST(test_options_program_name_is_never_parsed);
    RUN_TEST(test_options_null_entries_skipped);

    TEST_SUMMARY();
}

