#include "led.h"

#include <stdio.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

static led_mode_t status = LED_OFF, shown = LED_OFF;
static uint32_t since_ms, max_lag_us;
static bool lit;
static uint32_t rate = 10, flashes;
static bool follow;

void led_config(int connect_blink, bool sync) {
    rate = (uint32_t)connect_blink;
    follow = sync;
}

bool led_lit(void) {
    return lit;
}

void led_status(led_mode_t mode) {
    status = mode;
}

void led_update(bool transmitting, bool full_power, uint32_t edge_us) {
    static const char *const name[] = {"off", "blink (connecting)", "triple flash (failed)",
                                       "follows signal"};
    led_mode_t mode = transmitting ? follow ? LED_SIGNAL : LED_OFF : status;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    bool changed = mode != shown;
    if (changed) {
        uint32_t ms = now - since_ms;
        if (shown == LED_BUSY && ms)    // measured, to check the configured rate
            printf("led: %lu flashes in %lu ms\n", (unsigned long)flashes, (unsigned long)ms);
        flashes = 0;
        shown = mode;
        since_ms = now;
        printf("led: %s\n", name[mode]);
    }
    uint32_t t = now - since_ms;
    bool want = false;
    switch (mode) {
    case LED_OFF:
        break;
    case LED_BUSY:
        want = (uint64_t)t * rate % 1000 < 500;   // exactly rate flashes per second
        break;
    case LED_FAILED:        // 100 ms flashes at 0, 250 and 500 ms, repeating every 1.5 s
        want = t % 1500 < 750 && t % 1500 % 250 < 100;
        break;
    case LED_SIGNAL:
        want = full_power;
        break;
    }
    if (want == lit) return;
    lit = want;
    if (lit) flashes++;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, lit);
    if (mode == LED_SIGNAL && !changed) {
        uint32_t lag = time_us_32() - edge_us;
        if (lag > max_lag_us) max_lag_us = lag;
    }
}

uint32_t led_take_max_lag_us(void) {
    uint32_t v = max_lag_us;
    max_lag_us = 0;
    return v;
}
