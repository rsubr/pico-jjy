// JJY.INI parser. Pure C, no SDK dependencies.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CONFIG_MAX_BYTES 4096

// What the LED shows while transmitting
typedef enum {
    LED_TX_HEARTBEAT,       // the default
    LED_TX_SYNC,            // follows the JJY signal
    LED_TX_OFF,
} led_tx_t;

typedef struct {
    char ssid[33];
    char password[65];
    char ssid2[33];         // fallback network; empty = none
    char password2[65];
    int offset_min;         // transmitted time = JST + offset_min
    bool sleep;             // power saving
    uint32_t sync_hours;    // bit h: hour h of the transmitted time
    int wake_before;        // minutes
    int tx_minutes;
    int connect_blink;      // LED flashes per second while connecting, 1..10
    led_tx_t led_mode;
    int sleep_blink;        // seconds between flashes while asleep; 0 = none
    int gpio1, gpio2;       // antenna outputs, GP numbers: 0-22 or 26-28, different
} config_t;

#define ANTENNA_GPIO1 0         // physical pin 1
#define ANTENNA_GPIO2 1         // physical pin 2

void config_defaults(config_t *c);
// GP23-25 and 29 belong to the radio chip and power sensing on the Pico 2 W
bool config_gpio_ok(int gpio);
// Returns false if the file cannot be used. Problems are reported through report()
// by line number (0 = whole file); file content is never passed to it.
bool config_parse(const char *text, size_t len, config_t *c,
                  void (*report)(int line, const char *msg));
bool config_equal(const config_t *a, const config_t *b);

extern const char config_template[];
