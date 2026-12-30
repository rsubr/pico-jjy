#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "../src/jjy.h"

static int64_t jst(int y, int mon, int d, int h, int m) {
    struct tm tm = {.tm_year = y - 1900, .tm_mon = mon - 1, .tm_mday = d, .tm_hour = h, .tm_min = m};
    return (int64_t)timegm(&tm) - 9 * 3600;
}

static int field(const uint8_t *f, const int *pos, const int *w, int n) {
    int v = 0;
    for (int i = 0; i < n; i++) v += f[pos[i]] == JJY_ONE ? w[i] : 0;
    return v;
}

// Decode a frame and compare with libc's calendar
static void check(int64_t utc, int off) {
    jjy_time_t t;
    uint8_t f[60];
    time_t shifted = utc + 9 * 3600 + off * 60;
    struct tm tm;
    gmtime_r(&shifted, &tm);
    jjy_civil(utc, off, &t);
    assert(t.year == tm.tm_year + 1900 && t.month == tm.tm_mon + 1 && t.mday == tm.tm_mday);
    assert(t.hour == tm.tm_hour && t.min == tm.tm_min && t.sec == tm.tm_sec);
    assert(t.yday == tm.tm_yday + 1 && t.wday == tm.tm_wday);
    jjy_encode(&t, f);
#define F(n, ...) field(f, (const int[]){__VA_ARGS__}, w##n, n)
    static const int w7[] = {40, 20, 10, 8, 4, 2, 1}, w6[] = {20, 10, 8, 4, 2, 1},
                     w10[] = {200, 100, 80, 40, 20, 10, 8, 4, 2, 1},
                     w8[] = {80, 40, 20, 10, 8, 4, 2, 1}, w3[] = {4, 2, 1};
    assert(F(7, 1, 2, 3, 5, 6, 7, 8) == t.min);
    assert(F(6, 12, 13, 15, 16, 17, 18) == t.hour);
    assert(F(10, 22, 23, 25, 26, 27, 28, 30, 31, 32, 33) == t.yday);
    int h = 0, m = 0;
    for (int s = 12; s <= 18; s++) h += f[s] == JJY_ONE;
    for (int s = 1; s <= 8; s++) m += f[s] == JJY_ONE;
    assert(f[36] == h % 2 && f[37] == m % 2);
    if (t.min != 15 && t.min != 45) {
        assert(F(8, 41, 42, 43, 44, 45, 46, 47, 48) == t.year % 100);
        assert(F(3, 50, 51, 52) == t.wday);
    }
    for (int s = 0; s < 60; s++) assert((f[s] == JJY_MARKER) == (s == 0 || s % 10 == 9));
}

static void expect_ones(const uint8_t *f, const int *ones, int n) {
    for (int s = 0; s < 60; s++) {
        int want = (s == 0 || s % 10 == 9) ? JJY_MARKER : JJY_ZERO;
        for (int i = 0; i < n; i++)
            if (ones[i] == s) want = JJY_ONE;
        if (f[s] != want) printf("second %d: got %d want %d\n", s, f[s], want);
        assert(f[s] == want);
    }
}

int main(void) {
    jjy_time_t t;
    uint8_t f[60];

    // NICT test vector: 2004-04-01 17:25 JST, Thursday, day 92
    jjy_civil(jst(2004, 4, 1, 17, 25), 0, &t);
    assert(t.yday == 92 && t.wday == 4);
    jjy_encode(&t, f);
    const int nict[] = {2, 6, 8, 13, 16, 17, 18, 25, 28, 32, 37, 46, 50};
    expect_ones(f, nict, sizeof nict / sizeof *nict);

    // Year rollover, driven by UTC: 2026-12-31 15:00 UTC is 2027-01-01 00:00 JST
    jjy_civil(jst(2027, 1, 1, 0, 0) - 1, 0, &t);
    assert(t.year == 2026 && t.yday == 365 && t.hour == 23 && t.min == 59 && t.sec == 59 && t.wday == 4);
    jjy_civil(jst(2027, 1, 1, 0, 0), 0, &t);
    assert(t.year == 2027 && t.yday == 1 && t.hour == 0 && t.min == 0 && t.wday == 5);
    jjy_encode(&t, f);
    const int ny[] = {33, 43, 46, 47, 48, 50, 52};   // doy 1, year 27, Friday
    expect_ones(f, ny, sizeof ny / sizeof *ny);

    // Leap year
    jjy_civil(jst(2028, 2, 29, 12, 0), 0, &t);
    assert(t.yday == 60 && t.month == 2 && t.mday == 29);
    jjy_civil(jst(2028, 3, 1, 12, 0), 0, &t);
    assert(t.yday == 61);
    jjy_civil(jst(2028, 12, 31, 23, 59), 0, &t);
    assert(t.yday == 366);
    jjy_civil(jst(2029, 1, 1, 0, 0), 0, &t);
    assert(t.yday == 1 && t.year == 2029);

    // Every minute around the rollovers, then a coarse sweep to 2099
    for (int64_t u = jst(2026, 12, 30, 0, 0); u < jst(2027, 1, 3, 0, 0); u += 60) check(u, 0);
    for (int64_t u = jst(2028, 12, 30, 0, 0); u < jst(2029, 1, 2, 0, 0); u += 60) check(u, 0);
    for (int64_t u = jst(2024, 1, 1, 0, 0); u < jst(2099, 12, 31, 0, 0); u += 86400 + 3660) check(u, 0);

    // Offsets: -03:30 (India wall clock) and positive ones, across day and year ends
    jjy_civil(jst(2027, 1, 1, 3, 29), -210, &t);        // 2026-12-31 23:59, still Thursday
    assert(t.year == 2026 && t.month == 12 && t.mday == 31 && t.hour == 23 && t.min == 59);
    assert(t.yday == 365 && t.wday == 4);
    jjy_civil(jst(2027, 1, 1, 3, 30), -210, &t);
    assert(t.year == 2027 && t.mday == 1 && t.hour == 0 && t.min == 0 && t.yday == 1 && t.wday == 5);
    jjy_encode(&t, f);
    expect_ones(f, ny, sizeof ny / sizeof *ny);
    jjy_civil(jst(2028, 3, 1, 1, 0), -210, &t);         // back over a leap day
    assert(t.month == 2 && t.mday == 29 && t.hour == 21 && t.min == 30 && t.yday == 60);
    jjy_civil(jst(2026, 12, 31, 23, 0), 60, &t);        // forward into the new year
    assert(t.year == 2027 && t.yday == 1 && t.hour == 0 && t.wday == 5);
    jjy_civil(jst(2028, 12, 31, 20, 15), 345, &t);      // +05:45
    assert(t.year == 2029 && t.yday == 1 && t.hour == 2 && t.min == 0);
    static const int offs[] = {-1439, -210, -30, 30, 345, 1439};
    for (size_t i = 0; i < sizeof offs / sizeof *offs; i++)
        for (int64_t u = jst(2026, 12, 30, 0, 0); u < jst(2027, 1, 3, 0, 0); u += 60) check(u, offs[i]);

    // Call sign minute: structure and keying
    jjy_civil(jst(2027, 1, 1, 0, 15), 0, &t);
    jjy_encode(&t, f);
    for (int s = 40; s <= 48; s++) assert(f[s] == JJY_CALL);
    for (int s = 50; s <= 58; s++) assert(f[s] == JJY_ZERO);
    assert(f[38] == JJY_ZERO && f[39] == JJY_MARKER && f[49] == JJY_MARKER);
    jjy_edge_t e[JJY_MAX_EDGES];
    int on = 0, level = JJY_OFF, elements = 0;
    for (int s = 40; s <= 48; s++) {
        int n = jjy_second_edges(JJY_CALL, s, e);
        assert(n >= 1 && n < JJY_MAX_EDGES && e[0].ms == 0);
        for (int i = 0; i < n; i++) {
            if (i) assert(e[i].ms > e[i - 1].ms && e[i].ms < 1000);
            if (e[i].level == JJY_FULL && level != JJY_FULL) elements++, on = (s - 40) * 1000 + e[i].ms;
            if (e[i].level != JJY_FULL && level == JJY_FULL) {
                int len = (s - 40) * 1000 + e[i].ms - on;
                assert(len == 90 || len == 270);
            }
            level = e[i].level;
        }
    }
    assert(elements == 24 && level == JJY_OFF);

    // Pulse widths
    assert(jjy_second_edges(JJY_ZERO, 1, e) == 2 && e[1].ms == 800);
    assert(jjy_second_edges(JJY_ONE, 1, e) == 2 && e[1].ms == 500);
    assert(jjy_second_edges(JJY_MARKER, 0, e) == 2 && e[1].ms == 200);

    puts("all JJY encoder tests passed");
    return 0;
}
