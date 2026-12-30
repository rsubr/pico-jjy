// Just enough FAT12 for one config file in the root directory. Pure C.
#pragma once
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define VOLUME_SIZE (128 * 1024)
// Fixed place near the end of a 4 MB flash, outside anything a firmware image writes.
// The top 64 KB stays free: the SDK's UF2 workaround block lands in the last sector.
#define VOLUME_FLASH_OFFSET 0x3D0000
#define VOLUME_SECTOR 512

#define CONFIG_NAME "JJY     INI"      // 8.3 directory form of JJY.INI

#define FAT_NOT_FOUND (-1)
#define FAT_BAD (-2)                    // not a readable FAT12 volume
#define FAT_TOO_BIG (-3)

// Make an empty volume of VOLUME_SIZE bytes
void fat_format(uint8_t *img);
// Read a root directory file; returns its length or one of the errors above
int fat_read(const uint8_t *img, const char name[11], char *buf, size_t max);
// Add a root directory file that does not exist yet
bool fat_create(uint8_t *img, const char name[11], const void *data, size_t len);
