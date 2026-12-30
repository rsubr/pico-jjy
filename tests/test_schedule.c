#include <assert.h>
#include <stdio.h>

#include "../src/schedule.h"

#define DAY 86400
#define HM(h, m) ((h) * 3600 + (m) * 60)

int main(void) {
    const schedule_t s = {0x1F, 300, 900, 3600};        // 00..04 h, 5 min early, 15 min
    const int64_t d = 20817 * (int64_t)DAY;             // any midnight

    // midnight rollover: the 00:00 window starts the day before
    assert(schedule_window(&s, d - HM(0, 10)) == d - HM(0, 5));
    assert(schedule_window(&s, d - HM(0, 5)) == d - HM(0, 5));
    assert(schedule_window(&s, d - 1) == d - HM(0, 5));
    assert(schedule_window(&s, d) == d - HM(0, 5));
    assert(schedule_window(&s, d + HM(0, 10) - 1) == d - HM(0, 5));
    assert(schedule_window(&s, d + HM(0, 10)) == d + HM(0, 55));
    assert(schedule_window(&s, d + HM(4, 0)) == d + HM(3, 55));
    // the long daytime gap
    assert(schedule_window(&s, d + HM(4, 10)) == d + DAY - HM(0, 5));
    assert(schedule_window(&s, d + HM(12, 0)) == d + DAY - HM(0, 5));

    // every sync hour of a day is inside a window that started 5 min earlier
    for (int h = 0; h <= 4; h++) assert(schedule_window(&s, d + HM(h, 0)) == d + HM(h, 0) - 300);

    // a single late hour; windows long enough to overlap
    const schedule_t late = {1u << 23, 0, 7200, 3600};
    assert(schedule_window(&late, d + HM(0, 30)) == d - HM(1, 0));
    assert(schedule_window(&late, d + HM(1, 0)) == d + HM(23, 0));
    const schedule_t lap = {0x3, 300, 5400, 3600};
    assert(schedule_window(&lap, d + HM(1, 0)) == d - HM(0, 5));
    assert(schedule_window(&lap, d + HM(1, 25)) == d + HM(0, 55));

    assert(schedule_sleep_s(-500) == 0 && schedule_sleep_s(SCHEDULE_STAY_S) == 0);
    assert(schedule_sleep_s(181) == 121);
    assert(schedule_sleep_s(80000) == 70000);

    // staged sleep with a mistimed oscillator, without and with the drift correction
    for (int drift = -12; drift <= 12; drift++) {
        for (int corrected = 0; corrected <= 1; corrected++) {
            double now = d + HM(4, 10), rate = 1 + drift / 100.0, ratio = 1;
            int64_t start = schedule_window(&s, (int64_t)now), sleep;
            int stages = 0;
            while ((sleep = schedule_sleep_s(start - (int64_t)now)) > 0) {
                now += sleep / ratio * rate;
                if (corrected) ratio = rate;
                assert(++stages < 40);
            }
            // never later than 3 min before the watch listens
            assert((int64_t)now < start + s.lead_s - 180);
            assert(!drift || stages >= 2);
        }
    }

    // flash wakes: a 30 s grid from the start of the sleep, ending exactly at the end of it
    assert(schedule_next_wake(1000, 601000, 1000, 30000) == 31000);
    assert(schedule_next_wake(1000, 601000, 31000, 30000) == 61000);
    assert(schedule_next_wake(1000, 601000, 31900, 30000) == 61000);    // the flash took 900 ms
    assert(schedule_next_wake(1000, 601000, 59500, 30000) == 91000);    // too close: skip one
    assert(schedule_next_wake(1000, 601000, 571800, 30000) == 601000);
    assert(schedule_next_wake(1000, 93000, 61500, 30000) == 93000);     // no flash just before the end
    assert(schedule_next_wake(1000, 601000, 31000, 0) == 601000);       // flashes off
    int flashes = 0;
    for (int64_t t = 1000; (t = schedule_next_wake(1000, 601000, t, 30000)) != 601000; t += 900) flashes++;
    assert(flashes == 19);

    puts("all schedule tests passed");
    return 0;
}
