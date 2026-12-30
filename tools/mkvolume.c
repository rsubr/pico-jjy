// Host tool used by scripts/seed_config.py. Never prints file content.
//   mkvolume make < jjy.ini > volume.img    build a config volume
//   mkvolume check < volume.img             exit 0 if it holds a usable JJY.INI
#include <stdio.h>
#include <string.h>

#include "../src/config.h"
#include "../src/fat.h"

static void report(int line, const char *msg) {
    fprintf(stderr, "JJY.INI line %d: %s\n", line, msg);
}

static uint8_t img[VOLUME_SIZE];
static char text[CONFIG_MAX_BYTES + 1];

int main(int argc, char **argv) {
    config_t c;
    if (argc == 2 && !strcmp(argv[1], "make")) {
        size_t n = fread(text, 1, sizeof text, stdin);
        if (n > CONFIG_MAX_BYTES || !config_parse(text, n, &c, report)) return 1;
        fat_format(img);
        if (!fat_create(img, CONFIG_NAME, text, n)) return 1;
        return fwrite(img, 1, sizeof img, stdout) != sizeof img;
    }
    if (argc == 2 && !strcmp(argv[1], "check")) {
        if (fread(img, 1, sizeof img, stdin) != sizeof img) return 2;
        int n = fat_read(img, CONFIG_NAME, text, CONFIG_MAX_BYTES);
        return n >= 0 && config_parse(text, (size_t)n, &c, report) ? 0 : 1;
    }
    fprintf(stderr, "usage: mkvolume make|check\n");
    return 2;
}
