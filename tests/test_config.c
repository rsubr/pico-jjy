#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../src/config.h"
#include "../src/fat.h"

static int reports;
static void report(int line, const char *msg) {
    (void)line;
    (void)msg;
    reports++;
}

static bool parse(const char *s, config_t *c) {
    reports = 0;
    return config_parse(s, strlen(s), c, report);
}

static uint8_t img[VOLUME_SIZE];

int main(void) {
    config_t c, d;

    assert(parse("ssid=net\npassword=secret123\noffset=-03:30\nsleep=on\n", &c));
    assert(!strcmp(c.ssid, "net") && !strcmp(c.password, "secret123"));
    assert(c.offset_min == -210 && c.sleep && !reports);

    // BOM, CRLF, spaces, comments, section, case, no final newline
    assert(parse("\xef\xbb\xbf; c\r\n# c\r\n[wifi]\r\n  SSID =  my net  \r\n"
                 "Password= pa;ss#word \r\n Offset = +05:45 ; note\r\n\r\nSleep=OFF", &d));
    assert(!strcmp(d.ssid, "my net") && !strcmp(d.password, "pa;ss#word"));
    assert(d.offset_min == 345 && !d.sleep && !reports);
    assert(!config_equal(&c, &d) && config_equal(&c, &c));

    assert(parse("ssid=\" spaced \"\n", &c) && !strcmp(c.ssid, " spaced ") && !c.password[0]);
    assert(c.offset_min == 0 && !c.sleep);
    assert(parse("ssid=a\nwhat=1\nnoequals\n", &c) && reports == 2);

    static const struct { const char *s; int min; } good[] = {
        {"0", 0}, {"-0:30", -30}, {"9", 540}, {"+23:59", 1439}, {"-23:59", -1439}};
    for (size_t i = 0; i < sizeof good / sizeof *good; i++) {
        char t[64];
        snprintf(t, sizeof t, "ssid=a\noffset=%s\n", good[i].s);
        assert(parse(t, &c) && c.offset_min == good[i].min);
    }
    static const char *const bad[] = {"", "24:00", "1:60", "1:3", "--1", "3.5", "-03:30x", "IST", "100"};
    for (size_t i = 0; i < sizeof bad / sizeof *bad; i++) {
        char t[64];
        snprintf(t, sizeof t, "ssid=a\noffset=%s\n", bad[i]);
        assert(!parse(t, &c) && reports == 1);
    }
    assert(parse("ssid=a\nssid2= hot spot \npassword2=hotspot123\n", &c) && !reports);
    assert(!strcmp(c.ssid2, "hot spot") && !strcmp(c.password2, "hotspot123"));
    assert(parse("ssid=a\n", &d) && !d.ssid2[0] && !d.password2[0] && !config_equal(&c, &d));
    assert(parse("ssid=a\nssid2=\npassword2=\n", &d) && !reports);
    assert(!parse("ssid=a\nssid2=b\npassword2=short\n", &c));
    assert(!parse("ssid=a\nssid2=123456789012345678901234567890123\n", &c));
    assert(!parse("ssid2=b\n", &c));       // the primary is still required

    assert(parse("ssid=a\n", &c) && c.sync_hours == 0x1F && c.wake_before == 5 && c.tx_minutes == 25);
    assert(parse("ssid=a\nsync_hours= 23, 0 ,12 ; x\nwake_before=0\ntx_minutes=180\n", &d) && !reports);
    assert(d.sync_hours == (1u << 23 | 1u << 12 | 1) && !d.wake_before && d.tx_minutes == 180);
    assert(!config_equal(&c, &d));
    static const char *const bad_sleep[] = {"sync_hours=", "sync_hours=24", "sync_hours=1,",
        "sync_hours=one", "wake_before=60", "wake_before=-1", "tx_minutes=0", "tx_minutes=181", "tx_minutes=1.5"};
    for (size_t i = 0; i < sizeof bad_sleep / sizeof *bad_sleep; i++) {
        char t[64];
        snprintf(t, sizeof t, "ssid=a\n%s\n", bad_sleep[i]);
        assert(!parse(t, &c) && reports == 1);
    }

    // LED settings: defaults, clamping, fallbacks
    assert(parse("ssid=a\n", &c) && c.connect_blink == 10 && c.led_mode == LED_TX_HEARTBEAT && !c.sleep_blink);
    static const struct { const char *s; int blink, sleep_blink; led_tx_t mode; int reports; } led[] = {
        {"connect_blink=1", 1, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=7 ; x", 7, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=0", 1, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=-3", 1, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=25", 10, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=99999999999", 10, 0, LED_TX_HEARTBEAT, 0},
        {"connect_blink=fast", 10, 0, LED_TX_HEARTBEAT, 1},
        {"connect_blink=", 10, 0, LED_TX_HEARTBEAT, 1},
        {"connect_blink=2.5", 10, 0, LED_TX_HEARTBEAT, 1},
        {"led_mode=heartbeat", 10, 0, LED_TX_HEARTBEAT, 0},
        {"led_mode=SYNC ; x", 10, 0, LED_TX_SYNC, 0},
        {"led_mode=off", 10, 0, LED_TX_OFF, 0},
        {"led_mode=", 10, 0, LED_TX_HEARTBEAT, 1},
        {"led_mode=true", 10, 0, LED_TX_HEARTBEAT, 1},
        {"led_sync=true", 10, 0, LED_TX_HEARTBEAT, 0},
        {"led_sync=junk", 10, 0, LED_TX_HEARTBEAT, 0},
        {"sleep_blink=0", 10, 0, LED_TX_HEARTBEAT, 0},
        {"sleep_blink=1", 10, 5, LED_TX_HEARTBEAT, 0},
        {"sleep_blink=30", 10, 30, LED_TX_HEARTBEAT, 0},
        {"sleep_blink=99999", 10, 3600, LED_TX_HEARTBEAT, 0},
        {"sleep_blink=-1", 10, 0, LED_TX_HEARTBEAT, 1},
        {"sleep_blink=no", 10, 0, LED_TX_HEARTBEAT, 1}};
    for (size_t i = 0; i < sizeof led / sizeof *led; i++) {
        char t[64];
        snprintf(t, sizeof t, "ssid=a\n%s\n", led[i].s);
        assert(parse(t, &d) && reports == led[i].reports && d.connect_blink == led[i].blink);
        assert(d.sleep_blink == led[i].sleep_blink && d.led_mode == led[i].mode);
        bool same = led[i].blink == 10 && !led[i].sleep_blink && led[i].mode == LED_TX_HEARTBEAT;
        assert(config_equal(&c, &d) == same);
    }

    // antenna pins
    assert(parse("ssid=a\n", &c) && c.gpio1 == 0 && c.gpio2 == 1 && !reports);
    assert(!parse("\xff\xfes", &d) && d.gpio1 == 0 && d.gpio2 == 1);
    static const struct { const char *s; int g1, g2, reports; } pin[] = {
        {"antenna_gpio1=0\nantenna_gpio2=1", 0, 1, 0},
        {"antenna_gpio1=15 ; pin 20\nantenna_gpio2=2", 15, 2, 0},
        {"antenna_gpio1=22\nantenna_gpio2=28", 22, 28, 0},
        {"antenna_gpio1=26\nantenna_gpio2=27", 26, 27, 0},
        {"antenna_gpio1=1\nantenna_gpio2=0", 1, 0, 0},
        {"antenna_gpio1=5", 5, 1, 0},
        {"antenna_gpio2=5", 0, 5, 0},
        {"antenna_gpio1=1", 0, 1, 1},                        // same as the default second pin
        {"antenna_gpio1=7\nantenna_gpio2=7", 0, 1, 1},
        {"antenna_gpio1=23\nantenna_gpio2=5", 0, 1, 1},
        {"antenna_gpio1=5\nantenna_gpio2=24", 0, 1, 1},
        {"antenna_gpio1=25", 0, 1, 1},
        {"antenna_gpio1=29", 0, 1, 1},
        {"antenna_gpio1=30", 0, 1, 1},
        {"antenna_gpio1=-1", 0, 1, 1},
        {"antenna_gpio1=GP2", 0, 1, 1},
        {"antenna_gpio1=", 0, 1, 1}};
    for (size_t i = 0; i < sizeof pin / sizeof *pin; i++) {
        char t[96];
        snprintf(t, sizeof t, "ssid=a\n%s\n", pin[i].s);
        assert(parse(t, &d) && reports == pin[i].reports);   // never makes the file unusable
        assert(d.gpio1 == pin[i].g1 && d.gpio2 == pin[i].g2);
        assert(parse("ssid=a\n", &c));
        assert(config_equal(&c, &d) == (pin[i].g1 == 0 && pin[i].g2 == 1));
    }

    assert(!parse("", &c));
    assert(!parse("ssid=\n", &c));
    assert(!parse("ssid=a\npassword=short\n", &c));
    assert(!parse("ssid=a\nsleep=maybe\n", &c));
    assert(!parse("ssid=123456789012345678901234567890123\n", &c));
    assert(!parse("\xff\xfes", &c));
    assert(!parse(config_template, &c) && reports == 1);    // only the empty ssid

    // jjy.ini.example (shipped in releases) is the template with LF line ends
    static char example[CONFIG_MAX_BYTES], plain[CONFIG_MAX_BYTES];
    FILE *f = fopen("jjy.ini.example", "rb");
    assert(f);
    example[fread(example, 1, sizeof example - 1, f)] = 0;
    fclose(f);
    size_t n = 0;
    for (const char *t = config_template; *t; t++)
        if (*t != '\r') plain[n++] = *t;
    assert(!strcmp(example, plain));

    // ---- FAT ----
    static char buf[CONFIG_MAX_BYTES];
    memset(img, 0xFF, sizeof img);          // erased flash
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == FAT_BAD);
    memset(img, 0, sizeof img);
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == FAT_BAD);
    fat_format(img);
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == FAT_NOT_FOUND);
    static char big[3000];
    for (size_t i = 0; i < sizeof big; i++) big[i] = (char)(i * 7);
    assert(fat_create(img, "OTHER   TXT", "x", 1));
    assert(fat_create(img, CONFIG_NAME, big, sizeof big));
    assert(!fat_create(img, CONFIG_NAME, big, 1));
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == (int)sizeof big && !memcmp(buf, big, sizeof big));
    assert(fat_read(img, CONFIG_NAME, buf, 10) == FAT_TOO_BIG);

    // deleted and long-name entries in front of the file are skipped
    uint8_t *root = img + 3 * VOLUME_SECTOR;
    uint8_t *other = root + 32;
    memcpy(other, CONFIG_NAME, 11);
    other[11] = 0x0F;
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == (int)sizeof big);
    other[11] = 0x20;
    other[0] = 0xE5;
    assert(fat_read(img, CONFIG_NAME, buf, sizeof buf) == (int)sizeof big);

    // behind a partition table
    static uint8_t part[VOLUME_SIZE];
    fat_format(img);
    assert(fat_create(img, CONFIG_NAME, "ssid=a\n", 7));
    memcpy(part + 8 * VOLUME_SECTOR, img, VOLUME_SIZE - 8 * VOLUME_SECTOR);
    uint8_t *bpb = part + 8 * VOLUME_SECTOR;
    bpb[19] = (256 - 8) & 0xFF, bpb[20] = 0;
    part[446 + 8] = 8, part[510] = 0x55, part[511] = 0xAA;
    assert(fat_read(part, CONFIG_NAME, buf, sizeof buf) == 7 && !memcmp(buf, "ssid=a\n", 7));

    // random damage must never read or write out of bounds (checked by ASan)
    srand(1);
    static uint8_t clean[VOLUME_SIZE];
    memcpy(clean, img, sizeof img);
    for (int i = 0; i < 20000; i++) {
        memcpy(img, clean, 8 * VOLUME_SECTOR);
        for (int k = rand() % 8; k >= 0; k--) {
            int sector = (int[]){0, 0, 1, 3}[rand() % 4];
            int at = sector * VOLUME_SECTOR + (sector ? rand() % 96 : rand() % 64);
            img[at] = (uint8_t)rand();
        }
        fat_read(img, CONFIG_NAME, buf, sizeof buf);
        fat_create(img, "NEW     TXT", big, sizeof big);
    }

    puts("all config and FAT tests passed");
    return 0;
}
