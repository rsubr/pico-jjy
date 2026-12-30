// Minimal SNTP client with round-trip compensation
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef struct {
    int64_t offset_us;      // unix_us = time_us_64() + offset_us
    int64_t delay_us;       // round trip of the chosen sample
    int samples;            // valid replies
} ntp_result_t;

// Blocking; calls idle() while waiting. Call with the network up, from core 0.
bool ntp_query(const char *host, ntp_result_t *out, void (*idle)(void));
