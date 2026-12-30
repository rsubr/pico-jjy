// Powered-down sleep. Waking restarts the program; a few words survive in the always-on block.
#pragma once
#include <stdbool.h>
#include <stdint.h>

// Call once at boot: true if this start is the end of a sleep, false after power-up or a reset
bool power_woke(void);
// True if this start is the watchdog recovering from a power-down that did not happen
bool power_down_failed(void);
// Unix time in ms according to the always-on timer. Only after a wake, and only roughly.
int64_t power_estimate_utc_ms(void);
// Call with the first NTP time after a wake: measures how far the sleep clock drifted
void power_note_sync(int64_t utc_ms);
// Call right after power_woke(), before USB or anything else starts: if this wake is only for an
// LED flash, flashes and powers down again (does not return)
void power_blink_if_due(void);
// Print how long the flash wakes of the last sleep took
void power_report(void);
// Switch everything off for about this long, flashing the LED every blink_s seconds (0 = never).
// Call from core 0 with the transmitter stopped.
void power_sleep(int64_t utc_ms, int64_t seconds, int blink_s) __attribute__((noreturn));
