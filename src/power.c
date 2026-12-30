#include "power.h"

#include <stdio.h>

#include "hardware/powman.h"
#include "hardware/watchdog.h"
#include "pico/aon_timer.h"
#include "pico/cyw43_arch.h"
#include "pico/low_power.h"
#include "pico/multicore.h"
#include "pico/stdlib.h"

// powman scratch registers (6 and 7 belong to pico_low_power)
#define S_MAGIC 0
#define S_START_LO 1
#define S_START_HI 2
#define S_RATIO 3
#define MAGIC 0x4A4A5953u       // "JJYS"
#define PPM 1000000             // ratio: real ms per million ms counted while asleep

static bool woke, failed;
static int64_t start_ms, wake_ms;   // timer readings going to sleep and waking
static uint32_t ratio = PPM;

bool power_woke(void) {
    bool slept = powman_hw->scratch[S_MAGIC] == MAGIC && powman_timer_is_running();
    // a wake is not a watchdog reset: that means the power-down below got stuck
    woke = slept && !watchdog_caused_reboot();
    failed = slept && !woke;
    powman_hw->scratch[S_MAGIC] = 0;    // any other restart from here on is a fresh start
    if (woke) {
        start_ms = (int64_t)((uint64_t)powman_hw->scratch[S_START_HI] << 32 | powman_hw->scratch[S_START_LO]);
        ratio = powman_hw->scratch[S_RATIO];
        wake_ms = (int64_t)powman_timer_get_ms();   // the SDK has put the timer back on the crystal
    }
    return woke;
}

bool power_down_failed(void) {
    return failed;
}

int64_t power_estimate_utc_ms(void) {
    return start_ms + (wake_ms - start_ms) * ratio / PPM + ((int64_t)powman_timer_get_ms() - wake_ms);
}

void power_note_sync(int64_t utc_ms) {
    static bool done;
    if (!woke || done) return;
    done = true;
    int64_t counted = wake_ms - start_ms;       // by the low-power oscillator
    int64_t real = utc_ms - ((int64_t)powman_timer_get_ms() - wake_ms) - start_ms;
    printf("sleep: slept %lld s, the sleep timer was off by %+lld ms\n", real / 1000, counted - real);
    if (counted < 60000) return;        // too short to measure
    int64_t r = real * PPM / counted;
    if (r > PPM * 4 / 5 && r < PPM * 6 / 5) ratio = (uint32_t)r;
}

void power_sleep(int64_t utc_ms, int64_t seconds) {
    uint32_t ms = (uint32_t)(seconds * 1000 * PPM / ratio);
    printf("sleep: powering down for %lld s (timer %lu ms, ratio %lu ppm); replug USB to wake early\n",
           seconds, (unsigned long)ms, (unsigned long)ratio);
    stdio_flush();
    sleep_ms(300);
    // if anything from here on hangs, the watchdog restarts into a normal awake period
    watchdog_enable(8000, true);
    multicore_reset_core1();
    cyw43_arch_gpio_put(CYW43_WL_GPIO_LED_PIN, false);
    cyw43_arch_deinit();                // powers the radio down

    struct timespec ts = {.tv_sec = utc_ms / 1000, .tv_nsec = utc_ms % 1000 * 1000000};
    aon_timer_start(&ts);
    powman_hw->scratch[S_START_LO] = (uint32_t)utc_ms;
    powman_hw->scratch[S_START_HI] = (uint32_t)((uint64_t)utc_ms >> 32);
    powman_hw->scratch[S_RATIO] = ratio;
    powman_hw->scratch[S_MAGIC] = MAGIC;
    low_power_pstate_for_ms(ms, NULL, NULL);   // shuts USB and interrupts down itself

    watchdog_reboot(0, 0, 10);          // refused: start over, which is safe
    for (;;) tight_loop_contents();
}
