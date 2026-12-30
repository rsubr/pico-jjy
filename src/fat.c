#include "fat.h"

#include <string.h>

#define SECTORS (VOLUME_SIZE / VOLUME_SECTOR)
#define ENTRY 32

static unsigned get16(const uint8_t *p) { return p[0] | p[1] << 8; }
static uint32_t get32(const uint8_t *p) { return get16(p) | (uint32_t)get16(p + 2) << 16; }
static void put16(uint8_t *p, unsigned v) { p[0] = v, p[1] = v >> 8; }

typedef struct {
    uint32_t fat, fats, fat_sectors, root, root_entries, data, cluster_sectors, clusters;
} layout_t;

static bool boot_sector_ok(const uint8_t *b) {
    return get16(b + 11) == VOLUME_SECTOR && b[13] && !(b[13] & (b[13] - 1)) && get16(b + 14) &&
           (b[16] == 1 || b[16] == 2) && get16(b + 17) && get16(b + 22);
}

// Geometry from the BIOS parameter block, with or without a partition table in front
static bool layout(const uint8_t *img, layout_t *l) {
    uint32_t start = 0;
    if (!boot_sector_ok(img)) {
        if (get16(img + 510) != 0xAA55) return false;
        start = get32(img + 446 + 8);
        if (!start || start >= SECTORS || !boot_sector_ok(img + start * VOLUME_SECTOR)) return false;
    }
    const uint8_t *b = img + start * VOLUME_SECTOR;
    uint32_t total = get16(b + 19) ? get16(b + 19) : get32(b + 32);
    if (total > SECTORS - start) return false;
    l->cluster_sectors = b[13];
    l->fats = b[16];
    l->fat_sectors = get16(b + 22);
    l->root_entries = get16(b + 17);
    l->fat = start + get16(b + 14);
    l->root = l->fat + l->fats * l->fat_sectors;
    l->data = l->root + (l->root_entries * ENTRY + VOLUME_SECTOR - 1) / VOLUME_SECTOR;
    if (l->data >= start + total) return false;
    l->clusters = (start + total - l->data) / l->cluster_sectors;
    // FAT12 only, and the table must cover every cluster
    return l->clusters < 4085 && (l->clusters + 2) * 3 / 2 + 1 <= l->fat_sectors * VOLUME_SECTOR;
}

static unsigned fat_get(const uint8_t *fat, unsigned n) {
    unsigned v = get16(fat + n * 3 / 2);
    return n & 1 ? v >> 4 : v & 0xFFF;
}

static void fat_set(uint8_t *fat, unsigned n, unsigned v) {
    uint8_t *p = fat + n * 3 / 2;
    unsigned old = get16(p);
    put16(p, n & 1 ? (old & 0x000F) | v << 4 : (old & 0xF000) | v);
}

void fat_format(uint8_t *img) {
    static const uint8_t boot[62] = {
        0xEB, 0x3C, 0x90, 'M', 'S', 'D', 'O', 'S', '5', '.', '0',
        0x00, 0x02,             // bytes per sector
        1,                      // sectors per cluster
        1, 0,                   // reserved sectors
        2,                      // FAT copies
        64, 0,                  // root entries
        SECTORS & 0xFF, SECTORS >> 8,
        0xF8,                   // fixed media
        1, 0,                   // sectors per FAT
        1, 0, 1, 0,             // geometry
        0, 0, 0, 0, 0, 0, 0, 0,
        0x80, 0, 0x29, 'J', 'J', 'Y', '1',
        'J', 'J', 'Y', ' ', 'C', 'O', 'N', 'F', 'I', 'G', ' ',
        'F', 'A', 'T', '1', '2', ' ', ' ', ' ',
    };
    memset(img, 0, VOLUME_SIZE);
    memcpy(img, boot, sizeof boot);
    put16(img + 510, 0xAA55);
    for (int i = 1; i <= 2; i++) memcpy(img + i * VOLUME_SECTOR, "\xF8\xFF\xFF", 3);
    uint8_t *label = img + 3 * VOLUME_SECTOR;
    memcpy(label, boot + 43, 11);
    label[11] = 0x08;           // volume label entry
}

static const uint8_t *find(const uint8_t *img, const layout_t *l, const char name[11]) {
    const uint8_t *e = img + l->root * VOLUME_SECTOR;
    for (uint32_t i = 0; i < l->root_entries; i++, e += ENTRY) {
        if (!e[0]) break;
        // skip deleted entries, long name parts, labels and directories
        if (e[0] == 0xE5 || (e[11] & 0x18)) continue;
        if (!memcmp(e, name, 11)) return e;
    }
    return NULL;
}

int fat_read(const uint8_t *img, const char name[11], char *buf, size_t max) {
    layout_t l;
    if (!layout(img, &l)) return FAT_BAD;
    const uint8_t *e = find(img, &l, name);
    if (!e) return FAT_NOT_FOUND;
    uint32_t size = get32(e + 28);
    if (size > max) return FAT_TOO_BIG;
    unsigned cluster = get16(e + 26);
    size_t done = 0, chunk = l.cluster_sectors * VOLUME_SECTOR;
    while (done < size) {
        // the length check also bounds a looping chain
        if (cluster < 2 || cluster >= l.clusters + 2) return FAT_BAD;
        size_t n = size - done < chunk ? size - done : chunk;
        memcpy(buf + done, img + (l.data + (cluster - 2) * l.cluster_sectors) * VOLUME_SECTOR, n);
        done += n;
        cluster = fat_get(img + l.fat * VOLUME_SECTOR, cluster);
    }
    return (int)size;
}

bool fat_create(uint8_t *img, const char name[11], const void *data, size_t len) {
    layout_t l;
    if (!layout(img, &l) || find(img, &l, name)) return false;
    uint8_t *e = img + l.root * VOLUME_SECTOR;
    uint32_t i = 0;
    while (i < l.root_entries && e[0] && e[0] != 0xE5) i++, e += ENTRY;
    if (i == l.root_entries) return false;

    uint8_t *fat = img + l.fat * VOLUME_SECTOR;
    size_t chunk = l.cluster_sectors * VOLUME_SECTOR, need = (len + chunk - 1) / chunk, free = 0;
    for (unsigned c = 2; c < l.clusters + 2; c++) free += !fat_get(fat, c);
    if (need > free) return false;

    unsigned first = 0, prev = 0;
    size_t done = 0;
    for (unsigned c = 2; done < len; c++) {
        if (fat_get(fat, c)) continue;
        uint8_t *dst = img + (l.data + (c - 2) * l.cluster_sectors) * VOLUME_SECTOR;
        size_t n = len - done < chunk ? len - done : chunk;
        memset(dst, 0, chunk);
        memcpy(dst, (const uint8_t *)data + done, n);
        done += n;
        if (prev) fat_set(fat, prev, c);
        else first = c;
        fat_set(fat, c, 0xFFF);
        prev = c;
    }
    for (uint32_t k = 1; k < l.fats; k++)
        memcpy(fat + k * l.fat_sectors * VOLUME_SECTOR, fat, l.fat_sectors * VOLUME_SECTOR);

    memset(e, 0, ENTRY);
    memcpy(e, name, 11);
    e[11] = 0x20;               // archive
    put16(e + 16, 0x5D21);      // 2026-09-01, only so hosts show a sane date
    put16(e + 24, 0x5D21);
    put16(e + 26, first);
    put16(e + 28, len & 0xFFFF);
    put16(e + 30, len >> 16);
    return true;
}
