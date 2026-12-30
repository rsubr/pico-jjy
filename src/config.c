#include "config.h"

#include <string.h>

const char config_template[] =
    "; pico-jjy settings. Save, then eject the drive to apply.\r\n"
    "; Lines starting with ; or # are comments. Quote a value to keep outer spaces.\r\n"
    "\r\n"
    "; Wi-Fi network (2.4 GHz). Leave password empty for an open network.\r\n"
    "ssid=\r\n"
    "password=\r\n"
    "\r\n"
    "; Fallback network, e.g. a phone hotspot, tried when the first one fails. May stay empty.\r\n"
    "ssid2=\r\n"
    "password2=\r\n"
    "\r\n"
    "; Time sent to the watch = Japan time (JST, UTC+9) + offset, as +HH:MM or -HH:MM.\r\n"
    "; A watch set to Tokyo shows India time with -03:30.\r\n"
    "offset=+00:00\r\n"
    "\r\n"
    "; Power saving. off: transmit all the time. on: after power-up transmit for tx_minutes, then sleep,\r\n"
    "; waking wake_before minutes ahead of each hour in sync_hours (transmitted time) to transmit again.\r\n"
    "; Asleep there is no USB drive or serial port: unplug and plug in again to get them back.\r\n"
    "sleep=off\r\n"
    "sync_hours=0,1,2,3,4\r\n"
    "wake_before=5\r\n"
    "tx_minutes=25\r\n"
    "\r\n"
    "; LED. connect_blink: flashes per second while connecting (1-10). led_mode, while transmitting:\r\n"
    "; heartbeat = two short flashes every 5 s, sync = follow the JJY signal, off = dark.\r\n"
    "; sleep_blink: seconds between flashes while asleep (5-3600), 0 = no flashes.\r\n"
    "connect_blink=10\r\n"
    "led_mode=heartbeat\r\n"
    "sleep_blink=0\r\n"
    "\r\n"
    "; Antenna outputs, as GP numbers (not physical pin numbers): GP0 = pin 1, GP1 = pin 2.\r\n"
    "; Any two different pins of GP0-GP22 and GP26-GP28.\r\n"
    "antenna_gpio1=0\r\n"
    "antenna_gpio2=1\r\n";

static bool is_space(char c) {
    return c == ' ' || c == '\t' || c == '\r';
}

static void trim(const char **s, size_t *n) {
    while (*n && is_space(**s)) (*s)++, (*n)--;
    while (*n && is_space((*s)[*n - 1])) (*n)--;
}

static bool word_is(const char *s, size_t n, const char *word) {
    if (n != strlen(word)) return false;
    for (size_t i = 0; i < n; i++)
        if ((s[i] >= 'A' && s[i] <= 'Z' ? s[i] + 32 : s[i]) != word[i]) return false;
    return true;
}

// [+|-]H[H][:MM]
static bool parse_offset(const char *s, size_t n, int *out) {
    size_t i = 0;
    int sign = 1, h = 0, m = 0, digits = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) sign = s[i++] == '-' ? -1 : 1;
    for (; i < n && s[i] >= '0' && s[i] <= '9'; i++, digits++) h = h * 10 + s[i] - '0';
    if (digits < 1 || digits > 2 || h > 23) return false;
    if (i < n) {
        if (n - i != 3 || s[i] != ':') return false;
        for (i++; i < n; i++) {
            if (s[i] < '0' || s[i] > '9') return false;
            m = m * 10 + s[i] - '0';
        }
        if (m > 59) return false;
    }
    *out = sign * (h * 60 + m);
    return true;
}

// A whole number from min to max, nothing else
static bool parse_number(const char *s, size_t n, int min, int max, int *out) {
    int v = 0;
    if (n < 1 || n > 4) return false;
    for (size_t i = 0; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        v = v * 10 + s[i] - '0';
    }
    if (v < min || v > max) return false;
    *out = v;
    return true;
}

// A whole number with optional sign, clamped to min..max
static bool parse_clamped(const char *s, size_t n, int min, int max, int *out) {
    size_t i = 0;
    int sign = 1, v = 0;
    if (i < n && (s[i] == '+' || s[i] == '-')) sign = s[i++] == '-' ? -1 : 1;
    if (i == n) return false;
    for (; i < n; i++) {
        if (s[i] < '0' || s[i] > '9') return false;
        if (v < 100000) v = v * 10 + s[i] - '0';    // far past any limit: stop growing
    }
    v *= sign;
    *out = v < min ? min : v > max ? max : v;
    return true;
}

// Hours 0..23 separated by commas
static bool parse_hours(const char *s, size_t n, uint32_t *out) {
    uint32_t mask = 0;
    for (;;) {
        const char *comma = memchr(s, ',', n);
        const char *item = s;
        size_t item_n = comma ? (size_t)(comma - s) : n;
        int h;
        trim(&item, &item_n);
        if (!parse_number(item, item_n, 0, 23, &h)) return false;
        mask |= 1u << h;
        if (!comma) break;
        n -= (size_t)(comma + 1 - s);
        s = comma + 1;
    }
    *out = mask;
    return true;
}

// Copy a text value, removing one pair of surrounding quotes
static bool copy_value(char *dst, size_t size, const char *s, size_t n) {
    if (n >= 2 && s[0] == '"' && s[n - 1] == '"') s++, n -= 2;
    if (n >= size) return false;
    memcpy(dst, s, n);
    dst[n] = 0;
    return true;
}

bool config_gpio_ok(int gpio) {
    return (gpio >= 0 && gpio <= 22) || (gpio >= 26 && gpio <= 28);
}

void config_defaults(config_t *c) {
    memset(c, 0, sizeof *c);
    c->sync_hours = 0x1F;
    c->wake_before = 5;
    c->tx_minutes = 25;
    c->connect_blink = 10;
    c->gpio1 = ANTENNA_GPIO1;
    c->gpio2 = ANTENNA_GPIO2;
}

bool config_parse(const char *text, size_t len, config_t *c,
                  void (*report)(int line, const char *msg)) {
    bool ok = true;
#define FAIL(line, msg) (ok = false, report(line, msg))
    config_defaults(c);
    bool gpio_bad = false;
    if (len >= 2 && (!memcmp(text, "\xff\xfe", 2) || !memcmp(text, "\xfe\xff", 2))) {
        report(0, "file is UTF-16; save it as plain text (UTF-8)");
        return false;
    }
    if (len >= 3 && !memcmp(text, "\xef\xbb\xbf", 3)) text += 3, len -= 3;

    int line = 0;
    for (size_t pos = 0; pos < len;) {
        const char *s = text + pos;
        const char *end = memchr(s, '\n', len - pos);
        size_t n = end ? (size_t)(end - s) : len - pos;
        pos += n + 1;
        line++;
        trim(&s, &n);
        if (!n || *s == ';' || *s == '#' || *s == '[') continue;
        const char *eq = memchr(s, '=', n);
        if (!eq) {
            report(line, "ignored: no '='");
            continue;
        }
        const char *key = s, *val = eq + 1;
        size_t key_n = (size_t)(eq - s), val_n = n - key_n - 1;
        trim(&key, &key_n);
        trim(&val, &val_n);
        if (word_is(key, key_n, "ssid")) {
            if (!copy_value(c->ssid, sizeof c->ssid, val, val_n)) FAIL(line, "ssid longer than 32 bytes");
        } else if (word_is(key, key_n, "password")) {
            if (!copy_value(c->password, sizeof c->password, val, val_n))
                FAIL(line, "password longer than 64 bytes");
        } else if (word_is(key, key_n, "ssid2")) {
            if (!copy_value(c->ssid2, sizeof c->ssid2, val, val_n)) FAIL(line, "ssid2 longer than 32 bytes");
        } else if (word_is(key, key_n, "password2")) {
            if (!copy_value(c->password2, sizeof c->password2, val, val_n))
                FAIL(line, "password2 longer than 64 bytes");
        } else {
            // the other values cannot contain ; or #, so allow a trailing comment
            for (size_t i = 0; i < val_n; i++)
                if (val[i] == ';' || val[i] == '#') val_n = i;
            trim(&val, &val_n);
            if (word_is(key, key_n, "offset")) {
                if (!parse_offset(val, val_n, &c->offset_min))
                    FAIL(line, "offset must look like -03:30 or +05:00");
            } else if (word_is(key, key_n, "sleep")) {
                if (word_is(val, val_n, "on")) c->sleep = true;
                else if (word_is(val, val_n, "off")) c->sleep = false;
                else FAIL(line, "sleep must be on or off");
            } else if (word_is(key, key_n, "sync_hours")) {
                if (!parse_hours(val, val_n, &c->sync_hours))
                    FAIL(line, "sync_hours must be hours 0-23 separated by commas");
            } else if (word_is(key, key_n, "wake_before")) {
                if (!parse_number(val, val_n, 0, 59, &c->wake_before))
                    FAIL(line, "wake_before must be 0-59 minutes");
            } else if (word_is(key, key_n, "tx_minutes")) {
                if (!parse_number(val, val_n, 1, 180, &c->tx_minutes))
                    FAIL(line, "tx_minutes must be 1-180");
            // LED settings are cosmetic: a bad value means the default, not an unusable file
            } else if (word_is(key, key_n, "connect_blink")) {
                if (!parse_clamped(val, val_n, 1, 10, &c->connect_blink)) {
                    c->connect_blink = 10;
                    report(line, "connect_blink must be 1-10; using 10");
                }
            } else if (word_is(key, key_n, "led_mode")) {
                c->led_mode = LED_TX_HEARTBEAT;
                if (word_is(val, val_n, "sync")) c->led_mode = LED_TX_SYNC;
                else if (word_is(val, val_n, "off")) c->led_mode = LED_TX_OFF;
                else if (!word_is(val, val_n, "heartbeat"))
                    report(line, "led_mode must be heartbeat, sync or off; using heartbeat");
            } else if (word_is(key, key_n, "led_sync")) {
                // replaced by led_mode: old files still load, the value is ignored
            } else if (word_is(key, key_n, "sleep_blink")) {
                int v;
                if (val_n && val[0] != '-' && parse_clamped(val, val_n, 0, 3600, &v))
                    c->sleep_blink = v && v < 5 ? 5 : v;
                else {
                    c->sleep_blink = 0;
                    report(line, "sleep_blink must be 0 or 5-3600 seconds; using 0");
                }
            // a bad antenna pin keeps both defaults, never half of the user's pair
            } else if (word_is(key, key_n, "antenna_gpio1") || word_is(key, key_n, "antenna_gpio2")) {
                int *gpio = key[key_n - 1] == '1' ? &c->gpio1 : &c->gpio2;
                if (!parse_number(val, val_n, 0, 99, gpio) || !config_gpio_ok(*gpio)) {
                    gpio_bad = true;
                    report(line, "antenna pin must be a GP number 0-22 or 26-28; using GP0/GP1");
                }
            } else {
                report(line, "ignored: unknown key");
            }
        }
    }
    if (!gpio_bad && c->gpio1 == c->gpio2) {
        gpio_bad = true;
        report(0, "antenna_gpio1 and antenna_gpio2 are the same pin; using GP0/GP1");
    }
    if (gpio_bad) c->gpio1 = ANTENNA_GPIO1, c->gpio2 = ANTENNA_GPIO2;
    if (!c->ssid[0]) FAIL(0, "ssid is not set");
    size_t p = strlen(c->password);
    if (p && p < 8) FAIL(0, "password shorter than 8 characters");
    size_t p2 = strlen(c->password2);
    if (c->ssid2[0] && p2 && p2 < 8) FAIL(0, "password2 shorter than 8 characters");
    return ok;
#undef FAIL
}

bool config_equal(const config_t *a, const config_t *b) {
    return !strcmp(a->ssid, b->ssid) && !strcmp(a->password, b->password) &&
           !strcmp(a->ssid2, b->ssid2) && !strcmp(a->password2, b->password2) &&
           a->offset_min == b->offset_min && a->sleep == b->sleep &&
           a->sync_hours == b->sync_hours && a->wake_before == b->wake_before &&
           a->tx_minutes == b->tx_minutes && a->connect_blink == b->connect_blink &&
           a->led_mode == b->led_mode && a->sleep_blink == b->sleep_blink &&
           a->gpio1 == b->gpio1 && a->gpio2 == b->gpio2;
}
