#include "power.h"

#include <stdio.h>

#include "hardware/powman.h"
#include "hardware/watchdog.h"
#include "pico/aon_timer.h"
#include "pico/cyw43_arch.h"
#include "pico/low_power.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "schedule.h"
#include "tusb.h"

// powman scratch registers (6 and 7 belong to pico_low_power)
#define S_MAGIC 0       // MAGIC << 16 | longest flash wake in ms
#define S_START_LO 1
#define S_START_HI 2
#define S_CFG 3         // (ratio - RATIO_MIN) | blink_s << 19
#define S_PLAN 4        // length of this sleep in s << 15 | flashes so far
#define S_AWAKE 5       // ms spent awake for flashes during this sleep
#define MAGIC 0x4A59u   // "JY"
#define PPM 1000000             // ratio: real ms per million ms counted while asleep
#define RATIO_MIN (PPM * 4 / 5)
#define RATIO_MAX (PPM * 6 / 5)
#define FLASH_MS 50

static bool woke, failed, flash_due;
static int64_t start_ms, wake_ms;   // timer readings going to sleep and waking
static uint32_t ratio = PPM;
static uint32_t plan_s, flashes, awake_ms, longest_ms, blink_s;

// Timer reading at which this sleep ends. Time awake for flashes ran off the crystal and needs no
// drift correction.
static int64_t end_ms(void) {
    return start_ms + awake_ms + ((int64_t)plan_s * 1000 - awake_ms) * PPM / ratio;
}

static int64_t next_alarm(int64_t now) {
    return schedule_next_wake(start_ms, end_ms(), now, (int64_t)blink_s * 1000 * PPM / ratio);
}

bool power_woke(void) {
    bool slept = powman_hw->scratch[S_MAGIC] >> 16 == MAGIC && powman_timer_is_running();
    // a wake is not a watchdog reset: that means the power-down below got stuck
    woke = slept && !watchdog_caused_reboot();
    failed = slept && !woke;
    if (woke) {
        start_ms = (int64_t)((uint64_t)powman_hw->scratch[S_START_HI] << 32 | powman_hw->scratch[S_START_LO]);
        ratio = (powman_hw->scratch[S_CFG] & 0x7FFFF) + RATIO_MIN;
        blink_s = powman_hw->scratch[S_CFG] >> 19;
        plan_s = powman_hw->scratch[S_PLAN] >> 15;
        flashes = powman_hw->scratch[S_PLAN] & 0x7FFF;
        awake_ms = powman_hw->scratch[S_AWAKE];
        longest_ms = powman_hw->scratch[S_MAGIC] & 0xFFFF;
        wake_ms = (int64_t)powman_timer_get_ms();   // the SDK has put the timer back on the crystal
        flash_due = blink_s && end_ms() - wake_ms > 2000;
    }
    // any other restart from here on is a fresh start; a flash wake keeps the mark, so that the
    // watchdog can report it if it hangs
    if (!flash_due) powman_hw->scratch[S_MAGIC] = 0;
    return woke;
}

// Store the state and power down until the timer reads alarm_ms
static void __attribute__((noreturn)) power_down(int64_t alarm_ms) {
    powman_hw->scratch[S_START_LO] = (uint32_t)start_ms;
    powman_hw->scratch[S_START_HI] = (uint32_t)((uint64_t)start_ms >> 32);
    powman_hw->scratch[S_CFG] = (ratio - RATIO_MIN) | blink_s << 19;
    powman_hw->scratch[S_PLAN] = plan_s << 15 | flashes;
    powman_hw->scratch[S_AWAKE] = awake_ms;
    powman_hw->scratch[S_MAGIC] = MAGIC << 16 | longest_ms;
    // shuts USB and interrupts down itself
    low_power_pstate_until_aon_timer(from_us_since_boot((uint64_t)alarm_ms * 1000), NULL, NULL);

    watchdog_reboot(0, 0, 10);          // refused: start over, which is safe
    for (;;) tight_loop_contents();
}

// The alarm that woke us; the registers survive the power-down
static int64_t alarm_time_ms(void) {
    return (int64_t)((uint64_t)powman_hw->alarm_time_63to48 << 48 | (uint64_t)powman_hw->alarm_time_47to32 << 32 |
                     (uint64_t)powman_hw->alarm_time_31to16 << 16 | powman_hw->alarm_time_15to0);
}

void power_blink_if_due(void) {
    if (!flash_due) return;
    int64_t alarm = alarm_time_ms();
    // if anything from here on hangs, the watchdog restarts into a normal awake period
    watchdog_enable(8000, true);
    if (!cyw43_arch_init()) {           // no Wi-Fi: the LED is just a pin of the radio chip
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, true);
        sleep_ms(FLASH_MS);
        cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, false);
        cyw43_arch_deinit();            // powers the radio down
    }
    // powering down de-initialises USB, which must have been initialised; stay off the bus
    stdio_usb_init();
    tud_disconnect();

    int64_t now = (int64_t)powman_timer_get_ms();
    // from the alarm (so including the boot) to here, plus the SDK's wait in stdio_usb_deinit
    int64_t awake = now - alarm + PICO_STDIO_USB_DEINIT_DELAY_MS;
    if (awake > 0 && awake < 8000) {
        awake_ms += (uint32_t)awake;
        if (awake > longest_ms) longest_ms = (uint32_t)awake;
        if (flashes < 0x7FFF) flashes++;
    }
    power_down(next_alarm(now));
}

void power_report(void) {
    if (woke && flashes)
        printf("sleep: %lu LED flashes while asleep, awake %lu ms each on average, %lu ms at most\n",
               (unsigned long)flashes, (unsigned long)(awake_ms / flashes), (unsigned long)longest_ms);
}

bool power_down_failed(void) {
    return failed;
}

int64_t power_estimate_utc_ms(void) {
    return start_ms + awake_ms + (wake_ms - start_ms - awake_ms) * ratio / PPM +
           ((int64_t)powman_timer_get_ms() - wake_ms);
}

void power_note_sync(int64_t utc_ms) {
    static bool done;
    if (!woke || done) return;
    done = true;
    int64_t counted = wake_ms - start_ms - awake_ms;    // by the low-power oscillator
    int64_t real = utc_ms - ((int64_t)powman_timer_get_ms() - wake_ms) - start_ms - awake_ms;
    printf("sleep: slept %lld s, the sleep timer was off by %+lld ms\n", (real + awake_ms) / 1000,
           counted - real);
    if (counted < 60000) return;        // too short to measure
    int64_t r = real * PPM / counted;
    if (r > RATIO_MIN && r < RATIO_MAX) ratio = (uint32_t)r;
}

void power_sleep(int64_t utc_ms, int64_t seconds, int blink) {
    start_ms = utc_ms;
    plan_s = seconds < 0x1FFFF ? (uint32_t)seconds : 0x1FFFF;
    blink_s = (uint32_t)blink;
    flashes = awake_ms = longest_ms = 0;
    printf("sleep: powering down for %lld s (ratio %lu ppm), LED flash every %d s; replug USB to wake early\n",
           seconds, (unsigned long)ratio, blink);
    stdio_flush();
    sleep_ms(300);
    // if anything from here on hangs, the watchdog restarts into a normal awake period
    watchdog_enable(8000, true);
    multicore_reset_core1();
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, false);
    cyw43_arch_deinit();                // powers the radio down

    struct timespec ts = {.tv_sec = utc_ms / 1000, .tv_nsec = utc_ms % 1000 * 1000000};
    aon_timer_start(&ts);
    power_down(next_alarm((int64_t)powman_timer_get_ms()));
}
