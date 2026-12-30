#include "carrier.h"

#include <math.h>
#include <string.h>

#include "hardware/clocks.h"
#include "hardware/dma.h"
#include "hardware/gpio.h"
#include "hardware/pio.h"
#include "pico/stdlib.h"
#include "tx.pio.h"

#define HALF (CARRIER_PERIOD / 2)
#define D CARRIER_LOW_CYCLES
#define SEGMENTS 4
#define WAVE_WORDS (2 * SEGMENTS)

// Each segment: levels (bit 0 = first antenna pin, bit 1 = second) and length in cycles
typedef struct { uint16_t levels, cycles; } segment_t;
static const segment_t shape[3][SEGMENTS] = {
    [JJY_OFF] = {{0, HALF / 2}, {0, HALF / 2}, {0, HALF / 2}, {0, HALF / 2}},
    // the second pin lags the first by D cycles: both stay driven, differential pulses are D wide
    [JJY_LOW] = {{1, D}, {3, HALF - D}, {2, D}, {0, HALF - D}},
    [JJY_FULL] = {{1, HALF / 2}, {1, HALF / 2}, {2, HALF / 2}, {2, HALF / 2}},
};

// One carrier period per level: a GPIO bit mask and a delay for each segment. Must stay in RAM:
// DMA reads it continuously, including while the config drive erases or programs flash.
static uint32_t wave[3][WAVE_WORDS];

// Read by the control DMA channel at the end of every period
static const uint32_t *volatile wave_ptr = wave[JJY_OFF];

static PIO const tx_pio = pio0, probe_pio = pio1;
static uint pins[2];
static uint tx_sm, probe_sm[2], probe_offset;
static int data_ch, ctrl_ch, probe_ch[2];

#define PROBE_PERIODS 4
#define PROBE_SAMPLES (PROBE_PERIODS * CARRIER_PERIOD)
#define PROBE_WORDS ((PROBE_SAMPLES + 31) / 32)
static uint32_t probe_buf[2][PROBE_WORDS];
static float cos_tab[CARRIER_PERIOD], sin_tab[CARRIER_PERIOD];

static void pins_idle(void) {
    for (int i = 0; i < 2; i++) {
        gpio_init(pins[i]);             // SIO, output latch low
        gpio_set_dir(pins[i], GPIO_OUT);
        gpio_set_drive_strength(pins[i], GPIO_DRIVE_STRENGTH_12MA);
    }
}

void carrier_init(unsigned gpio1, unsigned gpio2) {
    hard_assert(clock_get_hz(clk_sys) == CARRIER_SYS_HZ);
    hard_assert(gpio1 < 32 && gpio2 < 32 && gpio1 != gpio2);
    pins[0] = gpio1;
    pins[1] = gpio2;
    pins_idle();
    for (int l = 0; l < 3; l++)
        for (int i = 0; i < SEGMENTS; i++) {
            uint levels = shape[l][i].levels;
            wave[l][2 * i] = (levels & 1u) << gpio1 | (levels >> 1 & 1u) << gpio2;
            wave[l][2 * i + 1] = shape[l][i].cycles - 3u;
        }

    // The program writes all 32 GPIO bits (only pins handed to this PIO react). Keep the whole
    // PIO to ourselves so it cannot override another state machine, e.g. the radio chip's SPI.
    pio_claim_sm_mask(tx_pio, (1u << NUM_PIO_STATE_MACHINES) - 1);
    tx_sm = 0;
    uint offset = pio_add_program(tx_pio, &wave_program);
    wave_program_init(tx_pio, tx_sm, offset, 1u << gpio1 | 1u << gpio2);

    data_ch = dma_claim_unused_channel(true);
    ctrl_ch = dma_claim_unused_channel(true);
    dma_channel_config c = dma_channel_get_default_config(data_ch);
    channel_config_set_dreq(&c, pio_get_dreq(tx_pio, tx_sm, true));
    channel_config_set_chain_to(&c, ctrl_ch);
    dma_channel_configure(data_ch, &c, &tx_pio->txf[tx_sm], wave[JJY_OFF], WAVE_WORDS, false);
    c = dma_channel_get_default_config(ctrl_ch);
    channel_config_set_read_increment(&c, false);
    dma_channel_configure(ctrl_ch, &c, &dma_hw->ch[data_ch].al3_read_addr_trig, &wave_ptr, 1, false);
    dma_channel_start(ctrl_ch);
    pio_sm_set_enabled(tx_pio, tx_sm, true);

    probe_offset = pio_add_program(probe_pio, &probe_program);
    for (int i = 0; i < 2; i++) {
        probe_sm[i] = pio_claim_unused_sm(probe_pio, true);
        probe_ch[i] = dma_claim_unused_channel(true);
    }
    for (int i = 0; i < CARRIER_PERIOD; i++) {
        float a = 2.0f * (float)M_PI * i / CARRIER_PERIOD;
        cos_tab[i] = cosf(a);
        sin_tab[i] = sinf(a);
    }
}

void carrier_set(jjy_level_t level) {
    wave_ptr = wave[level];
}

void carrier_enable(bool on) {
    if (on) {
        for (int i = 0; i < 2; i++) pio_gpio_init(tx_pio, pins[i]);
    } else {
        carrier_set(JJY_OFF);
        pins_idle();
    }
}

void carrier_probe(carrier_probe_t *r) {
    uint32_t mask = 0;
    for (int i = 0; i < 2; i++) {
        probe_program_init(probe_pio, probe_sm[i], probe_offset, pins[i]);
        dma_channel_config c = dma_channel_get_default_config(probe_ch[i]);
        channel_config_set_read_increment(&c, false);
        channel_config_set_write_increment(&c, true);
        channel_config_set_dreq(&c, pio_get_dreq(probe_pio, probe_sm[i], false));
        dma_channel_configure(probe_ch[i], &c, probe_buf[i], &probe_pio->rxf[probe_sm[i]], PROBE_WORDS, true);
        mask |= 1u << probe_sm[i];
    }
    pio_enable_sm_mask_in_sync(probe_pio, mask);     // both pins sampled on the same cycles
    for (int i = 0; i < 2; i++) dma_channel_wait_for_finish_blocking(probe_ch[i]);
    pio_set_sm_mask_enabled(probe_pio, mask, false);

    int high0 = 0, high1 = 0, pos = 0, neg = 0, rises = 0, first = 0, last = 0, prev = 1;
    float re = 0, im = 0;
    for (int i = 0; i < PROBE_SAMPLES; i++) {
        int a = probe_buf[0][i / 32] >> (i % 32) & 1, b = probe_buf[1][i / 32] >> (i % 32) & 1, d = a - b;
        high0 += a;
        high1 += b;
        if (d > 0) pos++;
        if (d < 0) neg++;
        if (d) {
            re += d * cos_tab[i % CARRIER_PERIOD];
            im += d * sin_tab[i % CARRIER_PERIOD];
        }
        if (a && !prev) {
            if (!rises++) first = i;
            last = i;
        }
        prev = a;
    }
    r->period = rises > 1 ? (float)(last - first) / (rises - 1) : 0;
    r->duty0 = (float)high0 / PROBE_SAMPLES;
    r->duty1 = (float)high1 / PROBE_SAMPLES;
    r->diff_pos = (float)pos / PROBE_SAMPLES;
    r->diff_neg = (float)neg / PROBE_SAMPLES;
    // A full +-1 square wave has a fundamental Fourier sum of samples * 2/pi
    r->amplitude = sqrtf(re * re + im * im) / (PROBE_SAMPLES * 2.0f / (float)M_PI);
}
