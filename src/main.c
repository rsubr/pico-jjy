// JJY 60 kHz time transmitter for Pico 2 W.
// Core 0: Wi-Fi, NTP, logging, LED. Core 1: keying on true second boundaries.
#include <stdio.h>
#include <string.h>

#include "carrier.h"
#include "config.h"
#include "hardware/powman.h"
#include "hardware/watchdog.h"
#include "jjy.h"
#include "led.h"
#include "lwip/dhcp.h"
#include "ntp.h"
#include "pico/critical_section.h"
#include "pico/cyw43_arch.h"
#include "pico/flash.h"
#include "pico/multicore.h"
#include "pico/stdio_usb.h"
#include "pico/stdlib.h"
#include "pico/util/queue.h"
#include "power.h"
#include "schedule.h"
#include "storage.h"

// A failed sync moves on to the next name: DNS caches one address per name, and a dead server
// would otherwise be retried until it expires.
static const char *const ntp_host[] = {"pool.ntp.org", "0.pool.ntp.org", "1.pool.ntp.org", "2.pool.ntp.org"};
#define RESYNC_FIRST_S 120      // early second sync to check the first one
#define RESYNC_S 3600
#define STALE_S (24 * 3600)
#define NO_SYNC_SLEEP_S 600     // after a wake, stop trying for NTP when there is time to sleep

static config_t config;          // read from JJY.INI at boot
static schedule_t schedule;     // used with sleep=on
static bool woke;               // this start is the end of a sleep
static volatile bool tx_hold;   // keeps the transmitter off until we know we stay awake

// ---- time shared between the cores ----
static critical_section_t lock;
static struct {
    bool valid;
    int64_t offset_us;
    uint64_t synced_at;
} clock_state;

static bool clock_get(int64_t *offset) {
    critical_section_enter_blocking(&lock);
    bool ok = clock_state.valid && time_us_64() - clock_state.synced_at < STALE_S * 1000000ull;
    *offset = clock_state.offset_us;
    critical_section_exit(&lock);
    return ok;
}

// ---- core 1 -> core 0 events ----
typedef enum { EV_START, EV_STOP, EV_FRAME, EV_RISE, EV_FALL } ev_type_t;
typedef struct {
    ev_type_t type;
    int64_t utc;
    jjy_sym_t sym;
    int32_t err_us;             // edge applied this long after its ideal time
    carrier_probe_t probe;
    uint8_t frame[60];
} event_t;
static queue_t events;

static void emit(const event_t *e) {
    queue_try_add(&events, e);  // never block the transmitter
}

// signal state for the LED, which core 0 drives
static volatile bool tx_on, tx_full;
static volatile uint32_t tx_edge_us;

// ---- core 1: transmitter ----
static void tx_core(void) {
    static event_t ev;
    static uint8_t frame[60];
    bool on = false;
    int64_t sec = 0, frame_min = -1;

    flash_safe_execute_core_init();     // lets core 0 park us while it writes flash
    for (;;) {
        int64_t offset;
        if (tx_hold || !clock_get(&offset)) {
            if (on) {
                carrier_enable(false);
                tx_on = on = false;
                ev.type = EV_STOP;
                emit(&ev);
            }
            sleep_ms(100);
            continue;
        }
        int64_t now = (int64_t)time_us_64() + offset;
        int64_t ahead = (sec + 1) * 1000000 - now;
        // follow on from the previous second unless the clock was stepped
        sec = (!on || ahead < -100000 || ahead > 1100000) ? now / 1000000 + 1 : sec + 1;

        int64_t minute = sec - sec % 60;
        if (minute != frame_min) {
            jjy_time_t t;
            jjy_civil(minute, config.offset_min, &t);
            jjy_encode(&t, frame);
            frame_min = minute;
            ev.type = EV_FRAME;
            ev.utc = minute;
            memcpy(ev.frame, frame, 60);
            emit(&ev);
        }
        int s = (int)(sec % 60);
        jjy_edge_t edge[JJY_MAX_EDGES];
        int n = jjy_second_edges(frame[s], s, edge);

        // wake early, then take the freshest offset for this second
        while ((int64_t)time_us_64() + offset < sec * 1000000 - 5000) sleep_us(500);
        if (!clock_get(&offset)) continue;
        uint64_t start = (uint64_t)(sec * 1000000 - offset);

        if (!on) {
            busy_wait_until(from_us_since_boot(start - 1000));
            carrier_set(JJY_OFF);
            carrier_enable(true);
            tx_on = on = true;
            ev.type = EV_START;
            ev.utc = sec;
            emit(&ev);
        }

        for (int i = 0; i < n; i++) {
            uint64_t at = start + edge[i].ms * 1000ull;
            busy_wait_until(from_us_since_boot(at));
            carrier_set(edge[i].level);
            int32_t err = (int32_t)(time_us_64() - at);
            tx_edge_us = (uint32_t)at;
            tx_full = edge[i].level == JJY_FULL;
            // log the second's start and, for data/marker seconds, the drop
            if (i == 0 || frame[s] != JJY_CALL) {
                busy_wait_us(1000);
                carrier_probe(&ev.probe);
                ev.type = i ? EV_FALL : EV_RISE;
                ev.utc = sec;
                ev.sym = frame[s];
                ev.err_us = err;
                emit(&ev);
            }
        }
    }
}

// ---- core 0 ----
static const char *const wday_name[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
static void update_led(void) {
    led_update(tx_on, tx_full, tx_edge_us);
}

static void print_probe(const carrier_probe_t *p) {
    printf("T=%.1f duty=%.3f/%.3f diff=+%.4f/-%.4f amp=%.4f",
           p->period, p->duty0, p->duty1, p->diff_pos, p->diff_neg, p->amplitude);
}

// "IST"-style label of the transmitted time: JST plus the configured offset
static const char *tx_label(void) {
    static char s[32];
    int m = config.offset_min, a = m < 0 ? -m : m;
    if (!m) return "JST";
    snprintf(s, sizeof s, "JST%c%02d:%02d", m < 0 ? '-' : '+', a / 60, a % 60);
    return s;
}

// run the LED and drain transmitter events
static void service(void) {
    static event_t ev;
    static const char *const sym_name[] = {"0 (800ms)", "1 (500ms)", "M (200ms)", "C (morse)"};
    update_led();
    while (queue_try_remove(&events, &ev)) {
        jjy_time_t t;
        update_led();   // so the LED state logged below is the one for this event
        switch (ev.type) {
        case EV_START:
            printf("tx: started, GP%d/GP%d driving %d Hz\n", config.gpio1, config.gpio2, CARRIER_HZ);
            break;
        case EV_STOP:
            printf("tx: stopped, GP%d/GP%d idle\n", config.gpio1, config.gpio2);
            break;
        case EV_FRAME:
            jjy_civil(ev.utc, config.offset_min, &t);
            printf("frame %04d-%02d-%02d %02d:%02d %s %s doy=%d: ", t.year, t.month, t.mday,
                   t.hour, t.min, tx_label(), wday_name[t.wday], t.yday);
            for (int i = 0; i < 60; i++) putchar("01MC"[ev.frame[i]]);
            putchar('\n');
            printf("led: max lag %lu us\n", (unsigned long)led_take_max_lag_us());
            led_report_heartbeat();
            break;
        case EV_RISE:
            jjy_civil(ev.utc, config.offset_min, &t);
            printf("%02d:%02d:%02d %s s%02d %s rise+%ldus ", t.hour, t.min, t.sec, tx_label(), t.sec,
                   sym_name[ev.sym], (long)ev.err_us);
            print_probe(&ev.probe);
            printf(" led=%d\n", led_lit());
            break;
        case EV_FALL:
            printf("  fall+%ldus ", (long)ev.err_us);
            print_probe(&ev.probe);
            printf(" led=%d\n", led_lit());
            break;
        }
    }
    storage_poll();
}

static void idle_for(uint32_t ms) {
    absolute_time_t end = make_timeout_time_ms(ms);
    do {
        service();
        sleep_ms(1);
    } while (!time_reached(end));
}

static bool wifi_up(void) {
    return cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA) == CYW43_LINK_UP;
}

// One attempt, on the primary or the fallback network in turn. Never prints the SSID or password.
static bool wifi_connect(void) {
    static bool fallback;
    if (!config.ssid2[0]) fallback = false;
    const char *ssid = fallback ? config.ssid2 : config.ssid;
    const char *password = fallback ? config.password2 : config.password;
    const char *which = fallback ? "fallback" : "primary";

    printf("wifi: connecting (%s)\n", which);
    led_status(LED_BUSY);
    cyw43_wifi_leave(&cyw43_state, CYW43_ITF_STA);
    // forget the last lease, so an address from the other network cannot count as connected
    cyw43_arch_lwip_begin();
    struct netif *n = &cyw43_state.netif[CYW43_ITF_STA];
    dhcp_release_and_stop(n);
    dhcp_start(n);
    cyw43_arch_lwip_end();

    uint32_t auth = password[0] ? CYW43_AUTH_WPA2_MIXED_PSK : CYW43_AUTH_OPEN;
    int err = cyw43_arch_wifi_connect_async(ssid, password[0] ? password : NULL, auth);
    int status = CYW43_LINK_DOWN;
    absolute_time_t end = make_timeout_time_ms(30000);
    while (!err && !time_reached(end)) {
        status = cyw43_tcpip_link_status(&cyw43_state, CYW43_ITF_STA);
        if (status == CYW43_LINK_UP) {
            cyw43_wifi_pm(&cyw43_state, CYW43_NONE_PM);    // power save adds latency
            printf("wifi: connected (%s), IP %s\n", which, ip4addr_ntoa(netif_ip4_addr(n)));
            fallback = false;       // a later reconnect starts with the primary again
            return true;
        }
        if (status < 0) break;
        idle_for(100);
    }
    printf("wifi: %s failed (err %d, status %d)\n", which, err, status);
    fallback = !fallback;
    led_status(LED_FAILED);
    return false;
}

static bool sync_clock(void) {
    static unsigned host;
    ntp_result_t r;
    led_status(LED_BUSY);
    if (!ntp_query(ntp_host[host % count_of(ntp_host)], &r, service)) {
        host++;
        printf("ntp: sync failed\n");
        led_status(LED_FAILED);
        return false;
    }
    critical_section_enter_blocking(&lock);
    bool had = clock_state.valid;
    int64_t step = r.offset_us - clock_state.offset_us;
    uint64_t age = time_us_64() - clock_state.synced_at;
    clock_state.offset_us = r.offset_us;
    clock_state.synced_at = time_us_64();
    clock_state.valid = true;
    critical_section_exit(&lock);

    int64_t utc_us = (int64_t)time_us_64() + r.offset_us;
    power_note_sync(utc_us / 1000);
    jjy_time_t t;
    jjy_civil(utc_us / 1000000, 0, &t);
    printf("ntp: synced, %d samples, best rtt %lld us; JST %04d-%02d-%02d %02d:%02d:%02d.%03d\n",
           r.samples, r.delay_us, t.year, t.month, t.mday, t.hour, t.min, t.sec,
           (int)(utc_us / 1000 % 1000));
    jjy_civil(utc_us / 1000000, config.offset_min, &t);
    printf("tx: time to send %04d-%02d-%02d %02d:%02d:%02d (%s)\n", t.year, t.month, t.mday, t.hour,
           t.min, t.sec, tx_label());
    if (had) printf("ntp: correction %+lld us after %llu s\n", step, age / 1000000);
    return true;
}

// sleep=on: decide whether to transmit, keep waiting, or power down until nearer the next window
static void power_step(void) {
    static uint64_t power_up_end;      // after power-up, transmit this long whatever the time
    int64_t offset, utc_ms;
    bool synced = clock_get(&offset);
    if (synced) utc_ms = ((int64_t)time_us_64() + offset) / 1000;
    else if (woke && time_us_64() >= NO_SYNC_SLEEP_S * 1000000ull) utc_ms = power_estimate_utc_ms();
    else return;

    if (synced && !woke && !power_up_end) power_up_end = time_us_64() + schedule.tx_s * 1000000ull;
    int64_t local_s = utc_ms / 1000 + 9 * 3600 + config.offset_min * 60;
    int64_t window = schedule_window(&schedule, local_s);
    int64_t seconds = schedule_sleep_s(window - local_s);
    if (!seconds || time_us_64() < power_up_end) {
        if (synced) tx_hold = false;
        return;
    }
    if (!storage_idle()) return;        // finish saving the user's edit first

    tx_hold = true;
    led_status(LED_OFF);
    while (tx_on) idle_for(10);
    idle_for(50);                       // log the stop
    jjy_time_t t;
    jjy_civil(window - 9 * 3600 - config.offset_min * 60, config.offset_min, &t);
    printf("sleep: next window starts %04d-%02d-%02d %02d:%02d:%02d (%s)%s\n", t.year, t.month, t.mday,
           t.hour, t.min, t.sec, tx_label(), synced ? "" : ", time estimated (no NTP)");
    power_sleep(utc_ms, seconds, config.sleep_blink);
}

int main(void) {
    woke = power_woke();
    power_blink_if_due();       // while asleep: flash and power down again
    storage_init();             // before USB exposes the drive
    stdio_init_all();
    critical_section_init(&lock);
    queue_init(&events, sizeof(event_t), 32);
    bool configured = storage_config(&config);     // defaults where the file says nothing usable
    carrier_init(config.gpio1, config.gpio2);      // antenna pins low until the first NTP sync

    // give a serial monitor a moment, but run without one
    for (int i = 0; i < (woke ? 30 : 80) && !stdio_usb_connected(); i++) sleep_ms(100);
    printf("\npico-jjy: clk_sys %d Hz / %d = %d Hz carrier; low drive = %d/%d cycles\n",
           CARRIER_SYS_HZ, CARRIER_PERIOD, CARRIER_HZ, CARRIER_LOW_CYCLES, CARRIER_PERIOD);
    printf("reset: chip_reset 0x%08lx, watchdog reason 0x%lx%s\n", (unsigned long)powman_hw->chip_reset,
           (unsigned long)watchdog_hw->reason, watchdog_enable_caused_reboot() ? " (watchdog timeout)" : "");
    storage_report();
    printf("antenna: GP%d/GP%d\n", config.gpio1, config.gpio2);
    if (woke) printf("sleep: woke up\n");
    power_report();
    if (power_down_failed()) printf("sleep: the last power-down failed, restarted by the watchdog\n");
    schedule = (schedule_t){config.sync_hours, config.wake_before * 60, config.tx_minutes * 60, 3600};
#ifdef JJY_TEST_SLEEP       // a "watch sync" every 400 s: 30 s early, 60 s long
    config.sleep = true;
    schedule = (schedule_t){0xFFFFFF, 30, 60, 400};
    config.sleep_blink = 20;
    printf("TEST: short sleep cycle\n");
#endif
    tx_hold = configured && config.sleep;
    // an unusable file still has parsed (or default) LED settings
    if (config.connect_blink) led_config(config.connect_blink, config.led_mode);
#ifdef JJY_TEST_FALLBACK       // the real network becomes the fallback, the primary is bogus
    strcpy(config.ssid2, config.ssid);
    strcpy(config.password2, config.password);
    strcpy(config.ssid, "jjy-test-no-such-net");
    printf("TEST: bogus primary network\n");
#endif

    while (cyw43_arch_init()) {
        printf("cyw43 init failed, retrying\n");
        sleep_ms(2000);
    }
    cyw43_arch_enable_sta_mode();
    multicore_launch_core1(tx_core);

    absolute_time_t next_sync = get_absolute_time();
    unsigned syncs = 0;
    for (;;) {
        if (!configured) {          // wait for the user to fix JJY.INI
            led_status(LED_FAILED);
            idle_for(30000);
            storage_report();
            continue;
        }
        if (config.sleep) power_step();
        if (!wifi_up()) {
            if (!wifi_connect()) idle_for(4500);       // three rounds of the failure pattern
            continue;
        }
        if (time_reached(next_sync)) {
            bool ok = sync_clock();
            if (ok) syncs++;
            uint32_t wait_s = ok ? (syncs == 1 ? RESYNC_FIRST_S : RESYNC_S) : (syncs ? 60 : 15);
            next_sync = make_timeout_time_ms(wait_s * 1000);
        }
        idle_for(10);
    }
}
