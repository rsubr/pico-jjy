#include "storage.h"

#include <stdio.h>
#include <string.h>

#include "fat.h"
#include "hardware/flash.h"
#include "hardware/watchdog.h"
#include "pico/flash.h"
#include "pico/stdlib.h"
#include "tusb.h"

#define SAVE_IDLE_US 1000000        // host quiet this long: save to flash
#define APPLY_IDLE_US 10000000      // and this long: apply without an eject

// USB callbacks only touch this copy; flash is written from the main loop
static uint8_t volume[VOLUME_SIZE];

static volatile uint32_t writes;        // sectors written by the host
static volatile uint64_t written_at;
static volatile bool ejected, flush_now;
static uint32_t saved, applied;      // values of writes already dealt with

static config_t boot_config;
static bool boot_ok, created;

#define MAX_PROBLEMS 8
static struct { int line; const char *msg; } problems[MAX_PROBLEMS];
static int problem_count;

static void note(int line, const char *msg) {
    if (problem_count < MAX_PROBLEMS) {
        problems[problem_count].line = line;
        problems[problem_count++].msg = msg;
    }
}

static bool load_config(config_t *c) {
    static char text[CONFIG_MAX_BYTES];
    problem_count = 0;
    config_defaults(c);             // used as far as they go even without a readable file
    int n = fat_read(volume, CONFIG_NAME, text, sizeof text);
    if (n < 0) {
        note(0, n == FAT_NOT_FOUND ? "no JJY.INI on the drive"
                : n == FAT_TOO_BIG ? "file is larger than 4 KB"
                                   : "drive filesystem is not readable");
        return false;
    }
    return config_parse(text, (size_t)n, c, note);
}

static void print_problems(void) {
    for (int i = 0; i < problem_count; i++) {
        if (problems[i].line) printf("config: JJY.INI line %d: %s\n", problems[i].line, problems[i].msg);
        else printf("config: %s\n", problems[i].msg);
    }
}

// ---- flash ----
static uint8_t sector_buf[FLASH_SECTOR_SIZE];

static void __not_in_flash_func(program_sector)(void *param) {
    uint32_t at = VOLUME_FLASH_OFFSET + (uint32_t)(uintptr_t)param;
    flash_range_erase(at, FLASH_SECTOR_SIZE);
    flash_range_program(at, sector_buf, FLASH_SECTOR_SIZE);
}

// Write every sector that differs. With core 1 running it is parked for each one;
// the carrier keeps going from PIO, DMA and RAM.
static bool save(void) {
    int count = 0;
    for (uint32_t at = 0; at < VOLUME_SIZE; at += FLASH_SECTOR_SIZE) {
        if (!memcmp(volume + at, (const void *)(XIP_BASE + VOLUME_FLASH_OFFSET + at), FLASH_SECTOR_SIZE))
            continue;
        memcpy(sector_buf, volume + at, FLASH_SECTOR_SIZE);
        if (flash_safe_execute(program_sector, (void *)(uintptr_t)at, 500) != PICO_OK) return false;
        count++;
    }
    if (count) printf("config: saved %d flash sector(s)\n", count);
    return true;
}

void storage_init(void) {
    extern char __flash_binary_end;
    hard_assert((uintptr_t)&__flash_binary_end <= XIP_BASE + VOLUME_FLASH_OFFSET);
    memcpy(volume, (const void *)(XIP_BASE + VOLUME_FLASH_OFFSET), VOLUME_SIZE);

    static char probe[1];
    int n = fat_read(volume, CONFIG_NAME, probe, 0);
    if (n == FAT_BAD) fat_format(volume);
    if (n == FAT_BAD || n == FAT_NOT_FOUND)
        created = fat_create(volume, CONFIG_NAME, config_template, strlen(config_template));
    if (created) {
        // core 1 is not running yet, so no lockout is needed
        for (uint32_t at = 0; at < VOLUME_SIZE; at += FLASH_SECTOR_SIZE) {
            memcpy(sector_buf, volume + at, FLASH_SECTOR_SIZE);
            uint32_t irq = save_and_disable_interrupts();
            program_sector((void *)(uintptr_t)at);
            restore_interrupts(irq);
        }
    }
    boot_ok = load_config(&boot_config);
}

bool storage_config(config_t *c) {
    *c = boot_config;
    return boot_ok;
}

void storage_report(void) {
    if (created) printf("config: wrote a template JJY.INI\n");
    // the boot-time problem list is only valid until the host edits the file
    if (!writes) print_problems();
    if (boot_ok) {
        int m = boot_config.offset_min, a = m < 0 ? -m : m;
        printf("config: loaded, offset %c%02d:%02d, sleep %s", m < 0 ? '-' : '+', a / 60, a % 60,
               boot_config.sleep ? "on" : "off");
        if (boot_config.sleep) {
            printf(", %d min from %d min before hours", boot_config.tx_minutes, boot_config.wake_before);
            for (int h = 0; h < 24; h++)
                if (boot_config.sync_hours >> h & 1) printf(" %d", h);
        }
        putchar('\n');
    } else {
        printf("config: unusable; edit JJY.INI on the USB drive, then eject it\n");
    }
}

bool storage_idle(void) {
    uint32_t w = writes;
    return w == saved && w == applied;
}

void storage_poll(void) {
    static uint64_t retry_at;
    uint32_t w = writes;
    bool flush = flush_now;
    uint64_t idle = time_us_64() - written_at;

    if (w != saved && (flush || idle >= SAVE_IDLE_US) && time_us_64() >= retry_at) {
        if (save()) saved = w;
        else {
            printf("config: flash save failed, retrying\n");
            retry_at = time_us_64() + 1000000;
        }
    }
    if (w != applied && w == saved && (flush || idle >= APPLY_IDLE_US)) {
        config_t c;
        bool ok = load_config(&c);
        if (writes != w) return;            // the host is still writing: look again later
        applied = w;
        if (!ok) {
            print_problems();
            printf("config: change not applied, still using the settings read at boot\n");
        } else if (!boot_ok || !config_equal(&c, &boot_config)) {
            printf("config: settings changed, rebooting\n");
            stdio_flush();
            watchdog_reboot(0, 0, 500);
            for (;;) tight_loop_contents();
        }
    }
    if (flush && w == saved) flush_now = false;
}

// ---- USB mass storage callbacks (run inside tud_task) ----
#define SECTOR_COUNT (VOLUME_SIZE / VOLUME_SECTOR)

void tud_msc_inquiry_cb(uint8_t lun, uint8_t vendor_id[8], uint8_t product_id[16], uint8_t product_rev[4]) {
    (void)lun;
    memcpy(vendor_id, "pico-jjy", 8);
    memcpy(product_id, "Config drive    ", 16);
    memcpy(product_rev, "1.0 ", 4);
}

bool tud_msc_test_unit_ready_cb(uint8_t lun) {
    if (ejected) tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);  // medium not present
    return !ejected;
}

void tud_msc_capacity_cb(uint8_t lun, uint32_t *block_count, uint16_t *block_size) {
    (void)lun;
    *block_count = SECTOR_COUNT;
    *block_size = VOLUME_SECTOR;
}

static bool in_range(uint32_t lba, uint32_t offset, uint32_t size) {
    return lba < SECTOR_COUNT && (uint64_t)lba * VOLUME_SECTOR + offset + size <= VOLUME_SIZE;
}

int32_t tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void *buffer, uint32_t size) {
    (void)lun;
    if (ejected || !in_range(lba, offset, size)) return -1;
    memcpy(buffer, volume + lba * VOLUME_SECTOR + offset, size);
    return (int32_t)size;
}

int32_t tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t *buffer, uint32_t size) {
    (void)lun;
    if (ejected || !in_range(lba, offset, size)) return -1;
    memcpy(volume + lba * VOLUME_SECTOR + offset, buffer, size);
    written_at = time_us_64();
    writes++;
    return (int32_t)size;
}

bool tud_msc_start_stop_cb(uint8_t lun, uint8_t power_condition, bool start, bool load_eject) {
    (void)lun;
    (void)power_condition;
    if (load_eject) {
        ejected = !start;
        if (!start) flush_now = true;
    }
    return true;
}

int32_t tud_msc_scsi_cb(uint8_t lun, uint8_t const cmd[16], void *buffer, uint16_t size) {
    (void)buffer;
    (void)size;
    if (cmd[0] == 0x35) return 0;       // SYNCHRONIZE CACHE: storage_poll saves shortly
    if (cmd[0] == SCSI_CMD_PREVENT_ALLOW_MEDIUM_REMOVAL) return 0;
    tud_msc_set_sense(lun, SCSI_SENSE_ILLEGAL_REQUEST, 0x20, 0x00);
    return -1;
}
