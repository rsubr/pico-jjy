// The onboard LED (one green colour, on the Wi-Fi chip). Core 0 only.
#pragma once
#include <stdbool.h>
#include <stdint.h>

typedef enum {
    LED_OFF,
    LED_BUSY,       // connecting to Wi-Fi or waiting for NTP: fast blink
    LED_FAILED,     // an attempt failed: triple flash, pause
    LED_SIGNAL,     // transmitting: on during full power
} led_mode_t;

// connect_blink: flashes per second in LED_BUSY. sync: follow the signal in LED_SIGNAL, else dark.
void led_config(int connect_blink, bool sync);
bool led_lit(void);
// What to show while not transmitting
void led_status(led_mode_t mode);
// Call often. edge_us is time_us_32() of the last signal edge, for the lag measurement.
void led_update(bool transmitting, bool full_power, uint32_t edge_us);
// Longest delay from a signal edge to the LED since the last call
uint32_t led_take_max_lag_us(void);
