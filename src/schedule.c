#include "schedule.h"

int64_t schedule_window(const schedule_t *s, int64_t local_s) {
    int64_t day_s = 24 * (int64_t)s->hour_s;
    // yesterday's last window may still be open; today's may all be over
    for (int64_t day = local_s / day_s - 1;; day++) {
        for (int h = 0; h < 24; h++) {
            if (!(s->hours >> h & 1)) continue;
            int64_t start = day * day_s + h * (int64_t)s->hour_s - s->lead_s;
            if (start + s->tx_s > local_s) return start;
        }
    }
}

int64_t schedule_sleep_s(int64_t until_s) {
    if (until_s <= SCHEDULE_STAY_S) return 0;
    int64_t margin = until_s / 8 > 60 ? until_s / 8 : 60;
    return until_s - margin;
}

int64_t schedule_next_wake(int64_t start, int64_t end, int64_t now, int64_t step) {
    if (step <= 0) return end;
    int64_t t = start + ((now - start) / step + 1) * step;
    if (t < now + 2000) t += step;
    return t > end - 3000 ? end : t;
}
