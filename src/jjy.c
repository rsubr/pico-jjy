#include "jjy.h"

#include <string.h>

void jjy_civil(int64_t unix_utc, int offset_min, jjy_time_t *t) {
    int64_t s = unix_utc + 9 * 3600 + offset_min * 60;
    int64_t days = s / 86400;
    int rem = (int)(s % 86400);
    t->hour = rem / 3600;
    t->min = rem / 60 % 60;
    t->sec = rem % 60;
    t->wday = (int)((days + 4) % 7);            // 1970-01-01 was a Thursday

    int y = 1970;
    for (;;) {
        int len = (y % 4 == 0 && (y % 100 != 0 || y % 400 == 0)) ? 366 : 365;
        if (days < len) break;
        days -= len;
        y++;
    }
    t->year = y;
    t->yday = (int)days + 1;

    int leap = y % 4 == 0 && (y % 100 != 0 || y % 400 == 0);
    const int mlen[12] = {31, 28 + leap, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
    int m = 0, d = (int)days;
    while (d >= mlen[m]) d -= mlen[m++];
    t->month = m + 1;
    t->mday = d + 1;
}

// BCD digits are MSB first; positions that carry no weight are skipped
static void put(uint8_t *f, int value, const int *weight, const int *pos, int n) {
    for (int i = 0; i < n; i++) {
        if (value >= weight[i]) {
            value -= weight[i];
            f[pos[i]] = JJY_ONE;
        }
    }
}

void jjy_encode(const jjy_time_t *t, uint8_t f[60]) {
    static const int min_w[] = {40, 20, 10, 8, 4, 2, 1}, min_p[] = {1, 2, 3, 5, 6, 7, 8};
    static const int hr_w[] = {20, 10, 8, 4, 2, 1}, hr_p[] = {12, 13, 15, 16, 17, 18};
    static const int doy_w[] = {200, 100, 80, 40, 20, 10, 8, 4, 2, 1},
                     doy_p[] = {22, 23, 25, 26, 27, 28, 30, 31, 32, 33};
    static const int yr_w[] = {80, 40, 20, 10, 8, 4, 2, 1}, yr_p[] = {41, 42, 43, 44, 45, 46, 47, 48};
    static const int wd_w[] = {4, 2, 1}, wd_p[] = {50, 51, 52};

    memset(f, JJY_ZERO, 60);
    f[0] = JJY_MARKER;
    for (int s = 9; s < 60; s += 10) f[s] = JJY_MARKER;

    put(f, t->min, min_w, min_p, 7);
    put(f, t->hour, hr_w, hr_p, 6);
    put(f, t->yday, doy_w, doy_p, 10);

    int pa1 = 0, pa2 = 0;
    for (int i = 0; i < 6; i++) pa1 ^= f[hr_p[i]] == JJY_ONE;
    for (int i = 0; i < 7; i++) pa2 ^= f[min_p[i]] == JJY_ONE;
    f[36] = pa1;
    f[37] = pa2;

    if (t->min == 15 || t->min == 45) {
        // Call sign in s40-48; s50-55 (interruption notice) stay 0
        for (int s = 40; s <= 48; s++) f[s] = JJY_CALL;
    } else {
        put(f, t->year % 100, yr_w, yr_p, 8);
        put(f, t->wday, wd_w, wd_p, 3);
        // LS1/LS2 (s53, s54) stay 0: NTP carries no advance leap second notice
    }
}

// "JJY JJY" in Morse, keyed 0/100 %, from 100 ms into s40; ends before s49
#define UNIT_MS 90
#define CALL_START_MS 100

int jjy_second_edges(jjy_sym_t sym, int sec, jjy_edge_t e[JJY_MAX_EDGES]) {
    if (sym != JJY_CALL) {
        e[0] = (jjy_edge_t){0, JJY_FULL};
        e[1] = (jjy_edge_t){sym == JJY_MARKER ? 200 : sym == JJY_ONE ? 500 : 800, JJY_LOW};
        return 2;
    }
    int from = (sec - 40) * 1000, t = CALL_START_MS, n = 1;
    e[0] = (jjy_edge_t){0, JJY_OFF};
    const char *p = ".--- .--- -.--/.--- .--- -.--";  // ' ' letter gap, '/' word gap
    for (; *p; p++) {
        if (*p == ' ') { t += 2 * UNIT_MS; continue; }   // element gap + 2 = 3 units
        if (*p == '/') { t += 6 * UNIT_MS; continue; }   // element gap + 6 = 7 units
        int on = t, off = t + (*p == '-' ? 3 : 1) * UNIT_MS;
        t = off + UNIT_MS;
        if (on <= from && off > from) e[0].level = JJY_FULL;
        if (on > from && on < from + 1000) e[n++] = (jjy_edge_t){on - from, JJY_FULL};
        if (off > from && off < from + 1000) e[n++] = (jjy_edge_t){off - from, JJY_OFF};
    }
    return n;
}
