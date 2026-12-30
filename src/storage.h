// The config volume: held in RAM, exposed over USB mass storage, saved to flash
#pragma once
#include <stdbool.h>

#include "config.h"

// Call before USB starts and before core 1 runs: loads the volume, creating the
// filesystem and a template JJY.INI if needed, then parses it.
void storage_init(void);
// The configuration read at boot; false if unusable
bool storage_config(config_t *c);
// Print how the boot-time parse went (without SSID or password)
void storage_report(void);
// No host write waiting to be saved or applied
bool storage_idle(void);
// From the core 0 loop: saves host writes to flash and reboots if the settings changed
void storage_poll(void);
