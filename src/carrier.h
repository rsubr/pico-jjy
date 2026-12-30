// 60 kHz differential carrier on any two GPIOs below 32
#pragma once
#include <stdbool.h>

#include "jjy.h"

#define CARRIER_HZ 60000
#define CARRIER_SYS_HZ 150000000
#define CARRIER_PERIOD (CARRIER_SYS_HZ / CARRIER_HZ)    // 2500 cycles, exact
// Differential pulse width for 10 % fundamental: PERIOD * asin(0.1) / pi = 79.7
#define CARRIER_LOW_CYCLES 80

typedef struct {
    float period;           // first pin's rising-edge spacing in clk_sys cycles (0 = no edges)
    float duty0, duty1;     // fraction of time high
    float diff_pos, diff_neg;   // fraction of time pin1-pin2 is +3V3 / -3V3
    float amplitude;        // 60 kHz component of pin1-pin2 relative to full antiphase
} carrier_probe_t;

void carrier_init(unsigned gpio1, unsigned gpio2);   // pins stay low (SIO) until enabled
void carrier_enable(bool on);
void carrier_set(jjy_level_t level);    // takes effect on a carrier period boundary
void carrier_probe(carrier_probe_t *r); // sample 4 periods of the real pin levels
