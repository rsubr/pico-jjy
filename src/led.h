// The onboard LED (one green colour, on the Wi-Fi chip). Core 0 only.
#pragma once
#include <stdbool.h>
#include <stdint.h>

#include "config.h"

typedef enum {
    LED_OFF,
    LED_BUSY,       // connecting to Wi-Fi or waiting for NTP: fast blink
    LED_FAILED,     // an attempt failed: triple flash, pause
    LED_SIGNAL,     // transmitting, led_mode=sync: on during full power
    LED_HEARTBEAT,  // transmitting, led_mode=heartbeat: two short flashes every 5 s
} led_mode_t;

// connect_blink: flashes per second in LED_BUSY. tx: what to show while transmitting.
void led_config(int connect_blink, led_tx_t tx);
bool led_lit(void);
// What to show while not transmitting
void led_status(led_mode_t mode);
// Call often. edge_us is time_us_32() of the last signal edge, for the lag measurement.
void led_update(bool transmitting, bool full_power, uint32_t edge_us);
// Longest delay from a signal edge to the LED since the last call
uint32_t led_take_max_lag_us(void);
// Measured heartbeat timing since the last call, printed if there was any
void led_report_heartbeat(void);
