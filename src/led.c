#include "led.h"

#include <stdio.h>

#include "pico/cyw43_arch.h"
#include "pico/stdlib.h"

static led_mode_t status = LED_OFF, shown = LED_OFF;
static uint32_t since_ms, max_lag_us;
static bool lit;
static uint32_t rate = 10, flashes;
static led_tx_t tx_shows;

#define BEAT_MS 5000        // two FLASH_MS flashes, FLASH_GAP_MS start to start, every BEAT_MS
#define FLASH_MS 50
#define FLASH_GAP_MS 200

// measured, to check the pattern on the serial log
typedef struct { uint32_t min, max, n; } range_t;
static range_t on_us, gap_us, beat_us;
static uint32_t rise_us, pair_us;

static void add(range_t *r, uint32_t v) {
    if (!r->n || v < r->min) r->min = v;
    if (v > r->max) r->max = v;
    r->n++;
}

static void measure(bool on) {
    uint32_t now = time_us_32();
    if (!on) {
        add(&on_us, now - rise_us);
        return;
    }
    rise_us = now;
    if (flashes % 2 == 0) add(&gap_us, now - pair_us);      // second flash of a pair
    else {
        if (flashes > 1) add(&beat_us, now - pair_us);
        pair_us = now;
    }
}

void led_report_heartbeat(void) {
    if (!on_us.n) return;
    printf("led: heartbeat %lu flashes, on %lu..%lu us, gap %lu..%lu us, period %lu..%lu us\n",
           (unsigned long)on_us.n, (unsigned long)on_us.min, (unsigned long)on_us.max,
           (unsigned long)gap_us.min, (unsigned long)gap_us.max, (unsigned long)beat_us.min,
           (unsigned long)beat_us.max);
    on_us = gap_us = beat_us = (range_t){0};
}

void led_config(int connect_blink, led_tx_t tx) {
    rate = (uint32_t)connect_blink;
    tx_shows = tx;
}

bool led_lit(void) {
    return lit;
}

void led_status(led_mode_t mode) {
    status = mode;
}

void led_update(bool transmitting, bool full_power, uint32_t edge_us) {
    static const char *const name[] = {"off", "blink (connecting)", "triple flash (failed)",
                                       "follows signal", "heartbeat"};
    static const led_mode_t while_tx[] = {[LED_TX_HEARTBEAT] = LED_HEARTBEAT, [LED_TX_SYNC] = LED_SIGNAL,
                                          [LED_TX_OFF] = LED_OFF};
    led_mode_t mode = transmitting ? while_tx[tx_shows] : status;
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
    case LED_HEARTBEAT:
        want = t % BEAT_MS < FLASH_MS || (t % BEAT_MS >= FLASH_GAP_MS && t % BEAT_MS < FLASH_GAP_MS + FLASH_MS);
        break;
    }
    if (want == lit) return;
    lit = want;
    if (lit) flashes++;
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, lit);
    if (mode == LED_HEARTBEAT) measure(lit);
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
