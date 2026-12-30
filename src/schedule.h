// When to be awake with sleep=on. Pure C, no SDK dependencies.
// "local" is the transmitted time in seconds: Unix time + 9 h + offset.
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t hours;         // bit h set: the watch syncs at hour h; at least one bit
    int lead_s;             // wake this long before the hour
    int tx_s;               // length of a transmit window, less than a day
    int hour_s;             // 3600; shorter only in hardware test builds
} schedule_t;

#define SCHEDULE_STAY_S 180     // a window this close is not worth sleeping for

// Start of the first window that has not ended at local_s (<= local_s when inside it)
int64_t schedule_window(const schedule_t *s, int64_t local_s);
// How long to power down with until_s left to the window start; 0 = stay awake.
// One stage covers at most 7/8 of it, so a slow oscillator cannot overshoot.
int64_t schedule_sleep_s(int64_t until_s);
// The next alarm while asleep from start to end (all ms): the next multiple of step after start that
// is at least 2 s away, or end itself once that would come within 3 s of it. step 0 = no flashes.
int64_t schedule_next_wake(int64_t start, int64_t end, int64_t now, int64_t step);
